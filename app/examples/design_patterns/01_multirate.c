/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "01_multirate"
#include "demo.h"

typedef struct
{
    ULONG value;
    RK_TICK stamp;
} ESTIMATE;

DECLARE_TASK(ForceTask, forceTask)
DECLARE_TASK(VisionTask, visionTask)
DECLARE_TASK(MotionTask, motionTask)
DECLARE_TASK(DisplayTask, displayTask)

#define ESTIMATE_WORDS (sizeof(ESTIMATE) / sizeof(ULONG))
#define N_BUFFERS 4U
#define FORCE_READY 1UL
#define VISION_READY 2UL
#define DISPLAY_READY 1UL
static RK_MRM forceMrm, directionMrm;
static RK_MRM_BUF forceDescriptors[N_BUFFERS];
static RK_MRM_BUF directionDescriptors[N_BUFFERS];
static ULONG forceStorage[N_BUFFERS][ESTIMATE_WORDS];
static ULONG directionStorage[N_BUFFERS][ESTIMATE_WORDS];

static ULONG motionUpdates, displayUpdates;
static ULONG ReadContactForce(RK_TICK *stamp)
{
    *stamp = kTickGet();
    return 100UL + *stamp;
}
static ULONG EstimateSurfaceDirection(RK_TICK *stamp)
{
    *stamp = kTickGet();
    return 200UL + *stamp;
}
static VOID ReportPublicationFailure(VOID)
{
    DesignPattCheck(RK_FALSE, "MRM reservation");
}
static RK_BOOL EstimatesUsable(RK_TICK force, RK_TICK direction, RK_TICK now)
{
    RK_TICK forceAge = now - force;
    RK_TICK directionAge = now - direction;
    RK_TICK skew = forceAge > directionAge ? forceAge - directionAge : directionAge - forceAge;
    return forceAge <= 2U && directionAge <= 5U && skew <= 5U;
}
static VOID UpdateCartesianReference(ULONG force, ULONG direction)
{
    ++motionUpdates;
    if (motionUpdates <= 6UL)
        DesignPattLog("tick=%lu motion force=%lu direction=%lu", kTickGet(), force, direction);
}
static VOID RequestSupervisoryHold(VOID)
{
    DesignPattLog("tick=%lu motion hold", kTickGet());
}
static VOID DisplayEstimates(ULONG force, ULONG direction)
{
    DesignPattLog("tick=%lu display force=%lu direction=%lu", kTickGet(), force, direction);
    if (++displayUpdates == 3UL)
    {
        DesignPattCheck(motionUpdates > 10UL, "motion progresses independently");
        DemoPass();
    }
}

static VOID Publish_(RK_MRM *mrmPtr, ULONG value, RK_TICK stamp)
{
    ESTIMATE sample = {value, stamp};
    RK_MRM_BUF *bufPtr = kMRMReserve(mrmPtr);
    if (bufPtr != NULL)
    {
        kMRMPublish(mrmPtr, bufPtr, &sample);
    }
    else
    {
        ReportPublicationFailure();
    }
}

static RK_BOOL Read_(RK_MRM *mrmPtr, ESTIMATE *samplePtr)
{
    RK_MRM_BUF *bufPtr = kMRMGet(mrmPtr, samplePtr);
    if (bufPtr == NULL)
    {
        return RK_FALSE;
    }
    kMRMUnget(mrmPtr, bufPtr);
    return RK_TRUE;
}

VOID ForceTask(VOID *argsPtr)
{
    (void)argsPtr;
    DesignPattRequire(kMRMInit(&forceMrm, forceDescriptors, forceStorage, N_BUFFERS, ESTIMATE_WORDS),
                "kMRMInit");
    kEventSet(motionTaskHandle, FORCE_READY);
    while (1)
    {
        DemoParkIfFinished();
        RK_TICK stamp;
        ULONG force = ReadContactForce(&stamp);
        Publish_(&forceMrm, force, stamp);
        kSleepRelease(2U);
    }
}

VOID VisionTask(VOID *argsPtr)
{
    (void)argsPtr;
    DesignPattRequire(
        kMRMInit(&directionMrm, directionDescriptors, directionStorage, N_BUFFERS, ESTIMATE_WORDS),
        "kMRMInit");
    kEventSet(motionTaskHandle, VISION_READY);
    while (1)
    {
        DemoParkIfFinished();
        RK_TICK stamp;
        ULONG direction = EstimateSurfaceDirection(&stamp);
        Publish_(&directionMrm, direction, stamp);
        kSleepRelease(5U);
    }
}

VOID MotionTask(VOID *argsPtr)
{
    (void)argsPtr;
    kEventGet(FORCE_READY | VISION_READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
    kEventSet(displayTaskHandle, DISPLAY_READY);
    while (1)
    {
        DemoParkIfFinished();
        ESTIMATE force, direction;
        if (Read_(&forceMrm, &force) && Read_(&directionMrm, &direction) &&
            EstimatesUsable(force.stamp, direction.stamp, kTickGet()))
        {
            UpdateCartesianReference(force.value, direction.value);
        }
        else
        {
            RequestSupervisoryHold();
        }
        kSleepRelease(2U);
    }
}

VOID DisplayTask(VOID *argsPtr)
{
    (void)argsPtr;
    kEventGet(DISPLAY_READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
    while (1)
    {
        DemoParkIfFinished();
        ESTIMATE force, direction;
        if (Read_(&forceMrm, &force) && Read_(&directionMrm, &direction))
        {
            DisplayEstimates(force.value, direction.value);
        }
        kSleepRelease(20U);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(ForceTask, forceTask, 2U);
    INIT_TASK(VisionTask, visionTask, 4U);
    INIT_TASK(MotionTask, motionTask, 3U);
    INIT_TASK(DisplayTask, displayTask, 12U);
    /* Publishers initialise their own MRMs before signalling Motion. */
}
