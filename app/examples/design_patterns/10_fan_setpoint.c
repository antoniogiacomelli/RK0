/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "10_fan_setpoint"
#include "demo.h"

typedef struct
{
    ULONG targetRpm;
    RK_TICK stamp;
} FAN_REFERENCE;

DECLARE_TASK(GatewayTask, gatewayTask)
DECLARE_TASK(FanTask, fanTask)
static RK_MAILBOX fanReference;
static ULONG referenceStorage[2];

static ULONG commands, appliedCount;
static VOID WaitForCanFanCommand(ULONG *target)
{
    if (commands == 3UL)
        DemoPark();
    *target = ++commands * 1000UL;
    DesignPattLog("tick=%lu CAN target=%lu rpm", kTickGet(), *target);
}
static RK_BOOL FanTargetAdmissible(ULONG target)
{
    return target <= 4000UL;
}
static RK_BOOL ReferenceAgeAdmissible(RK_TICK stamp, RK_TICK now)
{
    return now - stamp <= 15U;
}
static VOID ApplyFanReference(ULONG target)
{
    ++appliedCount;
    DesignPattLog("tick=%lu applied target=%lu rpm", kTickGet(), target);
    DesignPattCheck(target == 3000UL, "only latest command applied");
}
static VOID ApplyCommunicationLossPolicy(VOID)
{
    DesignPattLog("tick=%lu reference expired; simulated fan safe state", kTickGet());
    DesignPattCheck(appliedCount > 0UL, "valid target before communication loss");
    DemoPass();
}

VOID GatewayTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        FAN_REFERENCE reference;
        WaitForCanFanCommand(&reference.targetRpm);
        reference.stamp = kTickGet();
        if (FanTargetAdmissible(reference.targetRpm))
        {
            kMailboxOverwrite(&fanReference, &reference);
        }
    }
}

VOID FanTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        FAN_REFERENCE reference;
        if (kMailboxPeek(&fanReference, &reference) == RK_ERR_SUCCESS &&
            ReferenceAgeAdmissible(reference.stamp, kTickGet()))
        {
            ApplyFanReference(reference.targetRpm);
        }
        else
        {
            ApplyCommunicationLossPolicy();
        }
        kSleepRelease(5U);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(GatewayTask, gatewayTask, 4U);
    INIT_TASK(FanTask, fanTask, 5U);
    DesignPattRequire(kMailboxInit(&fanReference, referenceStorage, 2U, fanTaskHandle), "kMailboxInit");
}
