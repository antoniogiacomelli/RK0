/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "06_flow_meter"
#include "demo.h"
#include "demo_timer.h"

#define MAX_PENDING_PULSES 32U
#define MICROLITRES_PER_PULSE 250UL
DECLARE_TASK(MeterTask, meterTask)
static RK_SEMAPHORE pulses;
static volatile RK_BOOL pulseLoss;
static ULONG totalMicrolitres;

VOID FlowPulse_IRQHandler(VOID);
static volatile ULONG acceptedPulses, attemptedPulses;
static VOID ClearFlowPulseInterrupt(VOID)
{ /* TIM2 port cleared UIF. */
}
static VOID PulseFixture(VOID)
{
    static UINT burst;
    UINT count = burst == 0U ? 5U : burst == 1U ? 40U : 0U;
    ++burst;
    attemptedPulses += count;
    for (UINT i = 0U; i < count; ++i)
        FlowPulse_IRQHandler();
}
static VOID EnableFlowPulseInterrupt(VOID)
{
    DemoStartTimer(100000UL, PulseFixture);
}
static VOID MarkVolumeUnreliable(VOID)
{
    if (totalMicrolitres == acceptedPulses * MICROLITRES_PER_PULSE)
    {
        DesignPattLog("attempted=%lu accepted=%lu lost=%lu measured=%lu uL unreliable", attemptedPulses,
                acceptedPulses, attemptedPulses - acceptedPulses, totalMicrolitres);
        DesignPattCheck(attemptedPulses > acceptedPulses && acceptedPulses >= 37UL, "overflow accounted");
        DemoPass();
    }
}
static VOID UpdateVolumeEstimate(ULONG volume)
{
    DesignPattLog("volume=%lu uL", volume);
}

VOID FlowPulse_IRQHandler(VOID)
{
    ClearFlowPulseInterrupt();
    if (kSemaphorePost(&pulses) != RK_ERR_SUCCESS)
    {
        pulseLoss = RK_TRUE;
    }
    else
    {
        ++acceptedPulses;
    }
}

VOID MeterTask(VOID *argsPtr)
{
    (void)argsPtr;
    EnableFlowPulseInterrupt();
    while (1)
    {
        DemoParkIfFinished();
        kSemaphorePend(&pulses, RK_WAIT_FOREVER);
        totalMicrolitres += MICROLITRES_PER_PULSE;
        if (pulseLoss)
        {
            MarkVolumeUnreliable();
        }
        else
        {
            UpdateVolumeEstimate(totalMicrolitres);
        }
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(MeterTask, meterTask, 4U);
    pulseLoss = RK_FALSE;
    totalMicrolitres = 0UL;
    DesignPattRequire(kSemaphoreInit(&pulses, 0U, MAX_PENDING_PULSES, RK_WAIT_FIFO), "kSemaphoreInit");
    /* Enable the peripheral only after the kernel and object are ready. */
}
