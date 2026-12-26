/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "03b_probe_fusion"
#include "demo.h"

#define ACQUIRE 1UL
#define N_SENSORS 3U
#define ALL_SENSORS 7UL
#define INVALID_TEMP 0xFFFFFFFFUL
#define FUSION_PERIOD 20U

typedef struct
{
    ULONG round, sensorId, milliC;
    RK_TICK stamp;
} SAMPLE;

DECLARE_TASK(ProbeATask, probeATask)
DECLARE_TASK(ProbeBTask, probeBTask)
DECLARE_TASK(ProbeCTask, probeCTask)
DECLARE_TASK(FusionTask, fusionTask)

static RK_MAILBOX sampleBox;
static ULONG sampleStorage[4];
static ULONG round;

static ULONG accepted, rejected;
static ULONG ReadProbeMilliC(UINT id, RK_TICK *stamp)
{
    if (round == 3UL && id == 2U)
        kSleep(4U);
    *stamp = kTickGet();
    ULONG value = (round == 2UL && id == 1U) ? INVALID_TEMP : 24000UL + 300UL * id;
    DesignPattLog("round=%lu probe=%u value=%lu tick=%lu", round, id, value, *stamp);
    return value;
}
static RK_BOOL TemperatureInRange(ULONG value)
{
    return value >= 10000UL && value <= 50000UL;
}
static RK_BOOL AcquisitionSkewAcceptable(RK_TICK const *stamps)
{
    RK_TICK now = kTickGet();
    RK_TICK youngest = now - stamps[0];
    RK_TICK oldest = youngest;
    for (UINT id = 1U; id < N_SENSORS; ++id)
    {
        RK_TICK age = now - stamps[id];
        if (age < youngest)
            youngest = age;
        if (age > oldest)
            oldest = age;
    }
    return oldest - youngest <= 2U;
}
static VOID PublishAverageMilliC(ULONG mean)
{
    DesignPattLog("round=%lu accepted mean=%lu mC", round, mean);
    DesignPattCheck(mean == 24300UL && (round == 1UL || round == 4UL), "valid same-round mean");
    if (++accepted == 2UL)
    {
        DesignPattCheck(rejected == 2UL, "invalid/skewed rounds rejected");
        DemoPass();
    }
}
static VOID ReportInvalidMeasurementRound(VOID)
{
    ++rejected;
    DesignPattLog("round=%lu rejected", round);
}

static VOID Acquire_(UINT sensorId)
{
    while (1)
    {
        DemoParkIfFinished();
        kEventGet(ACQUIRE, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
        SAMPLE sample = {0};
        sample.round = round;
        sample.sensorId = sensorId;
        /* On failure, return INVALID_TEMP; capture the actual sample tick. */
        sample.milliC = ReadProbeMilliC(sensorId, &sample.stamp);
        kMailboxSend(&sampleBox, &sample, RK_WAIT_FOREVER);
    }
}

VOID ProbeATask(VOID *argsPtr)
{
    (void)argsPtr;
    Acquire_(0U);
}

VOID ProbeBTask(VOID *argsPtr)
{
    (void)argsPtr;
    Acquire_(1U);
}

VOID ProbeCTask(VOID *argsPtr)
{
    (void)argsPtr;
    Acquire_(2U);
}

VOID FusionTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        ++round;
        kEventSet(probeATaskHandle, ACQUIRE);
        kEventSet(probeBTaskHandle, ACQUIRE);
        kEventSet(probeCTaskHandle, ACQUIRE);

        ULONG receivedMask = 0UL;
        ULONG validMask = 0UL;
        ULONG sum = 0UL;
        RK_TICK stamps[N_SENSORS];

        while (receivedMask != ALL_SENSORS)
        {
            SAMPLE sample;
            kMailboxRecv(&sampleBox, &sample, RK_WAIT_FOREVER);
            if (sample.round != round || sample.sensorId >= N_SENSORS)
            {
                continue;
            }
            ULONG bit = 1UL << sample.sensorId;
            if (receivedMask & bit)
            {
                continue;
            }
            receivedMask |= bit;
            stamps[sample.sensorId] = sample.stamp;
            if (sample.milliC != INVALID_TEMP && TemperatureInRange(sample.milliC))
            {
                validMask |= bit;
                sum += sample.milliC;
            }
        }
        if (validMask == ALL_SENSORS && AcquisitionSkewAcceptable(stamps))
        {
            PublishAverageMilliC(sum / N_SENSORS);
        }
        else
        {
            ReportInvalidMeasurementRound();
        }
        kSleepRelease(FUSION_PERIOD);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(FusionTask, fusionTask, 2U);
    INIT_TASK(ProbeATask, probeATask, 4U);
    INIT_TASK(ProbeBTask, probeBTask, 5U);
    INIT_TASK(ProbeCTask, probeCTask, 6U);
    DesignPattRequire(kMailboxInit(&sampleBox, sampleStorage, 4U, fusionTaskHandle), "kMailboxInit");
}
