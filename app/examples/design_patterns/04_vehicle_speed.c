/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "04_vehicle_speed"
#include "demo.h"

typedef struct
{
    ULONG speedMmPerSecond;
    RK_TICK stamp;
} SPEED_READING;

#define N_BUFFERS 5U
#define SPEED_WORDS (sizeof(SPEED_READING) / sizeof(ULONG))
#define READY 1UL
DECLARE_TASK(SpeedTask, speedTask)
DECLARE_TASK(CruiseTask, cruiseTask)
DECLARE_TASK(WiperTask, wiperTask)
DECLARE_TASK(AudioTask, audioTask)

static RK_MRM speedMrm;
static RK_MRM_BUF speedDescriptors[N_BUFFERS];
static ULONG speedStorage[N_BUFFERS][SPEED_WORDS];

static ULONG cruiseCount, wiperCount, audioCount;
static ULONG MeasureVehicleSpeed(RK_TICK *stamp)
{
    *stamp = kTickGet();
    return 10000UL + *stamp * 100UL;
}
static VOID ReportSpeedPublicationFailure(VOID)
{
    DesignPattCheck(RK_FALSE, "speed MRM reservation");
}
static RK_BOOL SpeedValidForCruise(RK_TICK stamp)
{
    return kTickGet() - stamp <= 2U;
}
static RK_BOOL SpeedValidForWipers(RK_TICK stamp)
{
    return SpeedValidForCruise(stamp);
}
static RK_BOOL SpeedValidForAudio(RK_TICK stamp)
{
    return SpeedValidForCruise(stamp);
}
static VOID EvaluateCruiseReference(ULONG speed)
{
    if (++cruiseCount <= 4UL)
        DesignPattLog("tick=%lu cruise=%lu mm/s", kTickGet(), speed);
}
static VOID ReportSpeedUnavailable(VOID)
{
    DesignPattLog("speed unavailable");
}
static VOID AdjustWiperMode(ULONG speed)
{
    ++wiperCount;
    DesignPattLog("tick=%lu wiper speed=%lu", kTickGet(), speed);
}
static VOID AdjustVolumeCompensation(ULONG speed)
{
    DesignPattLog("tick=%lu audio speed=%lu", kTickGet(), speed);
    if (++audioCount == 3UL)
    {
        DesignPattCheck(cruiseCount > wiperCount && wiperCount > audioCount, "independent reader rates");
        DemoPass();
    }
}

static RK_BOOL ReadSpeed_(SPEED_READING *readingPtr)
{
    RK_MRM_BUF *bufPtr = kMRMGet(&speedMrm, readingPtr);
    if (bufPtr == NULL)
    {
        return RK_FALSE;
    }
    kMRMUnget(&speedMrm, bufPtr);
    return RK_TRUE;
}

VOID SpeedTask(VOID *argsPtr)
{
    (void)argsPtr;
    DesignPattRequire(kMRMInit(&speedMrm, speedDescriptors, speedStorage, N_BUFFERS, SPEED_WORDS),
                "kMRMInit");
    kEventSet(cruiseTaskHandle, READY);
    kEventSet(wiperTaskHandle, READY);
    kEventSet(audioTaskHandle, READY);
    while (1)
    {
        DemoParkIfFinished();
        SPEED_READING reading;
        reading.speedMmPerSecond = MeasureVehicleSpeed(&reading.stamp);
        RK_MRM_BUF *bufPtr = kMRMReserve(&speedMrm);
        if (bufPtr != NULL)
        {
            kMRMPublish(&speedMrm, bufPtr, &reading);
        }
        else
        {
            ReportSpeedPublicationFailure();
        }
        kSleepRelease(2U);
    }
}

VOID CruiseTask(VOID *argsPtr)
{
    (void)argsPtr;
    kEventGet(READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
    while (1)
    {
        DemoParkIfFinished();
        SPEED_READING reading;
        if (ReadSpeed_(&reading) && SpeedValidForCruise(reading.stamp))
        {
            EvaluateCruiseReference(reading.speedMmPerSecond);
        }
        else
        {
            ReportSpeedUnavailable();
        }
        kSleepRelease(2U);
    }
}

VOID WiperTask(VOID *argsPtr)
{
    (void)argsPtr;
    kEventGet(READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
    while (1)
    {
        DemoParkIfFinished();
        SPEED_READING reading;
        if (ReadSpeed_(&reading) && SpeedValidForWipers(reading.stamp))
        {
            AdjustWiperMode(reading.speedMmPerSecond);
        }
        kSleepRelease(10U);
    }
}

VOID AudioTask(VOID *argsPtr)
{
    (void)argsPtr;
    kEventGet(READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
    while (1)
    {
        DemoParkIfFinished();
        SPEED_READING reading;
        if (ReadSpeed_(&reading) && SpeedValidForAudio(reading.stamp))
        {
            AdjustVolumeCompensation(reading.speedMmPerSecond);
        }
        kSleepRelease(30U);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(SpeedTask, speedTask, 2U);
    INIT_TASK(CruiseTask, cruiseTask, 3U);
    INIT_TASK(WiperTask, wiperTask, 7U);
    INIT_TASK(AudioTask, audioTask, 12U);
}
