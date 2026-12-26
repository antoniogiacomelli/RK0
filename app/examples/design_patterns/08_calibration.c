/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "08_calibration"
#include "demo.h"

#define TABLE_READY 1UL
#define MEASUREMENT_ACK 1UL
#define DIAGNOSTIC_ACK 2UL
#define N_COEFFICIENTS 8U

typedef struct
{
    ULONG version;
    INT coefficient[N_COEFFICIENTS];
} CALIBRATION;

DECLARE_TASK(ConfigTask, configTask)
DECLARE_TASK(MeasurementTask, measurementTask)
DECLARE_TASK(DiagnosticTask, diagnosticTask)
static CALIBRATION staging;

static ULONG measurementVersion, diagnosticVersion, lastMeasuredVersion;
static VOID WaitForCalibrationUpdate(CALIBRATION *table)
{
    if (table->version == 3UL)
        DemoPark();
    kSleep(3U);
    ++table->version;
    for (UINT i = 0U; i < N_COEFFICIENTS; ++i)
        table->coefficient[i] = (INT)(table->version * 100UL + i);
    DesignPattLog("publish calibration version=%lu", table->version);
}
static VOID PerformCalibratedMeasurement(CALIBRATION const *table)
{
    if (lastMeasuredVersion != table->version)
    {
        lastMeasuredVersion = table->version;
        DesignPattLog("measurement using version=%lu", lastMeasuredVersion);
    }
}
static VOID DisplayCalibration(CALIBRATION const *table)
{
    DesignPattCheck(table->version == diagnosticVersion, "diagnostic local copy");
}

VOID ConfigTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        /* Waits for a commissioning/configuration request. */
        WaitForCalibrationUpdate(&staging);
        kEventSet(measurementTaskHandle, TABLE_READY);
        kEventSet(diagnosticTaskHandle, TABLE_READY);
        kEventGet(MEASUREMENT_ACK | DIAGNOSTIC_ACK, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
        DesignPattCheck(measurementVersion == staging.version && diagnosticVersion == staging.version,
                  "both readers copied this generation before ACK");
        DesignPattLog("both ACKs received for version=%lu", staging.version);
        if (staging.version == 3UL)
            DemoPass();
        /* Both copies are complete. Staging can now be overwritten. */
    }
}

VOID MeasurementTask(VOID *argsPtr)
{
    (void)argsPtr;
    CALIBRATION localTable;
    kEventGet(TABLE_READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
    localTable = staging;
    DesignPattCheck(localTable.coefficient[7] == (INT)(localTable.version * 100UL + 7UL),
              "measurement coherent copy");
    measurementVersion = localTable.version;
    DesignPattLog("measurement copied version=%lu", measurementVersion);
    kEventSet(configTaskHandle, MEASUREMENT_ACK);
    while (1)
    {
        DemoParkIfFinished();
        /* Copy at a boundary between measurements. */
        if (kEventGet(TABLE_READY, RK_EVENT_ALL, NULL, RK_NO_WAIT) == RK_ERR_SUCCESS)
        {
            localTable = staging;
            DesignPattCheck(localTable.coefficient[7] == (INT)(localTable.version * 100UL + 7UL),
                      "measurement coherent copy");
            measurementVersion = localTable.version;
            DesignPattLog("measurement copied version=%lu", measurementVersion);
            kEventSet(configTaskHandle, MEASUREMENT_ACK);
        }
        PerformCalibratedMeasurement(&localTable);
        kSleepRelease(2U);
    }
}

VOID DiagnosticTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        CALIBRATION localTable;
        kEventGet(TABLE_READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
        kSleep(5U); /* delayed independent reader */
        localTable = staging;
        DesignPattCheck(localTable.coefficient[7] == (INT)(localTable.version * 100UL + 7UL),
                  "diagnostic coherent copy");
        diagnosticVersion = localTable.version;
        DesignPattLog("diagnostic copied version=%lu", diagnosticVersion);
        kEventSet(configTaskHandle, DIAGNOSTIC_ACK);
        DisplayCalibration(&localTable);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(MeasurementTask, measurementTask, 3U);
    INIT_TASK(ConfigTask, configTask, 5U);
    INIT_TASK(DiagnosticTask, diagnosticTask, 10U);
    /* Task-event flags belong to each task; no separate flag object. */
}
