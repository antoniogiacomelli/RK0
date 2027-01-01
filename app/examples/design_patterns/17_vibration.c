/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "17_vibration"
#include "demo.h"

#define N_SAMPLES 64U
#define N_BLOCKS 2U
#define BUFFER_CEILING 3U

typedef struct
{
    ULONG sequence;
    RK_TICK captureStamp;
    SHORT samples[N_SAMPLES];
} VIBRATION_FRAME;

DECLARE_TASK(AcquisitionTask, acquisitionTask)
DECLARE_TASK(AnalysisTask, analysisTask)
DECLARE_TASK(ReportingTask, reportingTask)
static RK_MESG_ENDPOINT acquisitionEndpoint, analysisEndpoint;
RK_DECLARE_MESG_POOL(framePool, frameStorage, VIBRATION_FRAME, N_BLOCKS)

static ULONG captures, processed;
static VOID WaitForAccelerationBlock(SHORT *samples, UINT count, RK_TICK *stamp)
{
    kSleep(3U);
    ++captures;
    *stamp = kTickGet();
    for (UINT i = 0U; i < count; ++i)
        samples[i] = (SHORT)captures;
}
static VOID ReportFrameTransferFailure(VOID)
{
    DesignPattCheck(RK_FALSE, "message transfer");
}
static ULONG ComputeVibrationEnergy(SHORT const *samples, UINT count)
{
    DesignPattCheck(kTaskGetPrio(analysisTaskHandle) == BUFFER_CEILING,
              "ceiling follows transferred ownership");
    ULONG energy = 0UL;
    for (UINT i = 0U; i < count; ++i)
        energy += (ULONG)(samples[i] * samples[i]);
    DesignPattLog("tick=%lu analysis owns block effective-prio=%u", kTickGet(),
            (unsigned)kTaskGetPrio(analysisTaskHandle));
    return energy;
}
static VOID PublishVibrationResult(ULONG seq, ULONG energy)
{
    DesignPattLog("seq=%lu energy=%lu after-free-prio=%u", seq, energy,
            (unsigned)kTaskGetPrio(analysisTaskHandle));
    DesignPattCheck(seq == ++processed && energy == N_SAMPLES * seq * seq &&
                  kTaskGetPrio(analysisTaskHandle) == 8U,
              "energy and ceiling withdrawal");
    if (processed == 4UL)
        DemoPass();
}
static VOID SendInstrumentHeartbeat(VOID)
{
    DesignPattLog("tick=%lu reporter heartbeat", kTickGet());
}

VOID AcquisitionTask(VOID *argsPtr)
{
    (void)argsPtr;
    VIBRATION_FRAME frame;
    ULONG sequence = 0UL;
    while (1)
    {
        DemoParkIfFinished();
        /* Driver returns only when the private capture is complete. */
        WaitForAccelerationBlock(frame.samples, N_SAMPLES, &frame.captureStamp);
        frame.sequence = ++sequence;
        RK_MESG *mesgPtr = NULL;
        kMesgAlloc(&framePool, &mesgPtr, RK_WAIT_FOREVER);
        VIBRATION_FRAME *framePtr = RK_MESG_PAYLOAD(mesgPtr, VIBRATION_FRAME);
        *framePtr = frame;
        DesignPattCheck(kTaskGetPrio(acquisitionTaskHandle) == BUFFER_CEILING, "allocator ceiling");
        DesignPattLog("tick=%lu acquisition seq=%lu ceiling=%u", kTickGet(), sequence,
                (unsigned)kTaskGetPrio(acquisitionTaskHandle));
        if (kMesgSend(analysisTaskHandle, mesgPtr) != RK_ERR_SUCCESS)
        {
            kMesgFree(mesgPtr);
            ReportFrameTransferFailure();
        }
        /* On success, ownership has moved. Do not access framePtr. */
    }
}

VOID AnalysisTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RK_MESG *mesgPtr = NULL;
        kMesgWait(acquisitionTaskHandle, &mesgPtr, RK_WAIT_FOREVER);
        VIBRATION_FRAME *framePtr = RK_MESG_PAYLOAD(mesgPtr, VIBRATION_FRAME);
        ULONG sequence = framePtr->sequence;
        ULONG energy = ComputeVibrationEnergy(framePtr->samples, N_SAMPLES);
        kMesgFree(mesgPtr);
        /* The original buffer is free before logging or subsequent work. */
        PublishVibrationResult(sequence, energy);
    }
}

VOID ReportingTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        SendInstrumentHeartbeat();
        kSleepRelease(10U);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(AcquisitionTask, acquisitionTask, 5U);
    INIT_TASK(AnalysisTask, analysisTask, 8U);
    INIT_TASK(ReportingTask, reportingTask, 6U);
    DesignPattRequire(kMesgEndpointInit(&acquisitionEndpoint, acquisitionTaskHandle, RK_MESG_SEND_ONLY),
                "kMesgEndpointInit");
    DesignPattRequire(kMesgEndpointInit(&analysisEndpoint, analysisTaskHandle, RK_MESG_SEND_RECV),
                "kMesgEndpointInit");
    DesignPattRequire(
        kMesgPoolInit(&framePool, &frameStorage, sizeof(VIBRATION_FRAME), N_BLOCKS, BUFFER_CEILING),
        "kMesgPoolInit");
}
