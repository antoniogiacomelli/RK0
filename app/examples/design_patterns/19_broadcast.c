/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "19_broadcast"
#include "demo.h"
#include "demo_timer.h"

typedef struct
{
    ULONG bits;
    RK_TICK stamp;
} INPUT_SNAPSHOT;

DECLARE_TASK(PatternCheckTask, patternCheckTask)
DECLARE_TASK(EdgeTimingTask, edgeTimingTask)
DECLARE_TASK(SampleControlTask, sampleControlTask)
static RK_BROADCAST_MESG inputBroadcast;
static ULONG broadcastStorage[2];
/* These counters have a single ISR writer; task-side readers need a snapshot. */
static volatile ULONG missedBroadcasts;
static volatile ULONG incompleteCohorts;

VOID SampleTimer_IRQHandler(VOID);
static ULONG snapshots, firstBits, patternCount, edgeCount;
static RK_TICK firstStamp;
static VOID ClearSampleTimerInterrupt(VOID)
{ /* TIM2 port cleared UIF. */
}
static ULONG ReadDiagnosticInputBank(VOID)
{
    return ++snapshots;
}
static VOID StartSampleTimerInterrupt(VOID)
{
    DemoStartTimer(50000UL, SampleTimer_IRQHandler);
}
static VOID EvaluateInputPattern(ULONG bits, RK_TICK stamp)
{
    ++patternCount;
    if (patternCount <= 5UL)
        DesignPattLog("pattern received bits=%lu stamp=%lu", bits, stamp);
    if (patternCount == 1UL)
    {
        firstBits = bits;
        firstStamp = stamp;
    }
}
static VOID EvaluateObservedEdges(ULONG bits, RK_TICK stamp)
{
    ++edgeCount;
    if (edgeCount <= 4UL)
        DesignPattLog("edge received bits=%lu stamp=%lu", bits, stamp);
    if (edgeCount == 1UL)
        DesignPattCheck(bits == firstBits && stamp == firstStamp, "same committed snapshot");
    kSleep(8U); /* misses the next 5-tick sample */
}
static VOID ReportSamplingCoverage(ULONG missed, ULONG partial)
{
    DesignPattLog("coverage missed=%lu partial=%lu pattern=%lu edge=%lu", missed, partial, patternCount,
            edgeCount);
    if (patternCount > 4UL)
    {
        DesignPattCheck(partial > 0UL && patternCount > edgeCount, "late receiver excluded from cohort");
        DemoPass();
    }
}

VOID SampleTimer_IRQHandler(VOID)
{
    ClearSampleTimerInterrupt();
    INPUT_SNAPSHOT snapshot = {ReadDiagnosticInputBank(), kTickGet()};
    UINT cohortSize = 0U;
    RK_ERR err = kBroadcastMesgSend(&inputBroadcast, &snapshot, &cohortSize);
    if (err != RK_ERR_SUCCESS)
    {
        ++missedBroadcasts;
    }
    else if (cohortSize != 2U)
    {
        ++incompleteCohorts;
    }
}

VOID PatternCheckTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        INPUT_SNAPSHOT snapshot;
        kBroadcastMesgRecv(&inputBroadcast, &snapshot, RK_WAIT_FOREVER);
        EvaluateInputPattern(snapshot.bits, snapshot.stamp);
    }
}

VOID EdgeTimingTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        INPUT_SNAPSHOT snapshot;
        kBroadcastMesgRecv(&inputBroadcast, &snapshot, RK_WAIT_FOREVER);
        EvaluateObservedEdges(snapshot.bits, snapshot.stamp);
    }
}

VOID SampleControlTask(VOID *argsPtr)
{
    (void)argsPtr;
    /* Both higher-priority receiver tasks have entered their receive wait. */
    StartSampleTimerInterrupt();
    while (1)
    {
        DemoParkIfFinished();
        RK_CR_AREA
        RK_CR_ENTER
        ULONG missed = missedBroadcasts;
        ULONG partial = incompleteCohorts;
        RK_CR_EXIT
        ReportSamplingCoverage(missed, partial);
        kSleepRelease(100U);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(PatternCheckTask, patternCheckTask, 3U);
    INIT_TASK(EdgeTimingTask, edgeTimingTask, 4U);
    INIT_TASK(SampleControlTask, sampleControlTask, 10U);
    DesignPattRequire(kBroadcastMesgInit(&inputBroadcast, broadcastStorage, 2U), "kBroadcastMesgInit");
    /* Configure the timer ISR and RK0 post-processing service. */
}
