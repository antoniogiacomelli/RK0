/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "20_dispense_retry"
#include "demo.h"

#define REPLY_TIMEOUT 20U

#define DISPENSE_OK 0UL
#define DISPENSE_BAD_COMMAND 1UL
#define DISPENSE_ID_MISMATCH 2UL
#define DISPENSE_UNEXPECTED_ID 3UL

typedef struct
{
    ULONG transactionId;
    ULONG targetMicrolitres;
} DISPENSE_COMMAND;

typedef struct
{
    ULONG transactionId;
    ULONG status;
    ULONG measuredMicrolitres;
} DISPENSE_REPLY;

DECLARE_TASK(ControllerTask, controllerTask)
DECLARE_TASK(DispenserTask, dispenserTask)
static RK_CHANNEL dispenserChannel;

/* NUCLEO-F103RB LD2 (PA5) stands in for the dispenser.
 * Count actual GPIO input transitions on this pin and retain each command ID. */
#define RCC_APB2ENR RK_HW_REG(0x40021018UL)
#define GPIOA_CRL RK_HW_REG(0x40010800UL)
#define GPIOA_IDR RK_HW_REG(0x40010808UL)
#define GPIOA_BSRR RK_HW_REG(0x40010810UL)
#define LED_PIN (1UL << 5U)
#define OBSERVE_REPLY 1UL

DECLARE_TASK(ReplyObserverTask, replyObserverTask)
static const DISPENSE_COMMAND orders[] = {
    {1UL, 2500UL}, {1UL, 3000UL}, {3UL, 4500UL}, {2UL, 0UL}, {2UL, 4000UL}};
static const ULONG expectedStatus[] = {DISPENSE_OK, DISPENSE_ID_MISMATCH, DISPENSE_UNEXPECTED_ID,
                                       DISPENSE_BAD_COMMAND, DISPENSE_OK};
static ULONG activeId, risingEdges, accepted, outcomes, timeouts, busyRetries;
static ULONG edgeIds[2];
static RK_BOOL firstClosed, observerFinished;
static RK_TICK callStart;

static RK_BOOL WaitForLedLevel(RK_BOOL high)
{
    /* The input path samples the physical pad on the APB clock. */
    for (UINT i = 0U; i < 1000U; ++i)
    {
        if (((GPIOA_IDR & LED_PIN) != 0UL) == high)
            return RK_TRUE;
    }
    DesignPattLog("PA5 readback failure CRL=0x%lx ODR=0x%lx IDR=0x%lx", GPIOA_CRL,
                  RK_HW_REG(0x4001080CUL), GPIOA_IDR);
    return RK_FALSE;
}

static VOID ConfigureActuator(VOID)
{
    RCC_APB2ENR |= 1UL << 2U;
    (void)RCC_APB2ENR;
    GPIOA_BSRR = LED_PIN << 16U;
    GPIOA_CRL = (GPIOA_CRL & ~(0xFUL << 20U)) | (2UL << 20U); /* 2 MHz push-pull */
}

static RK_BOOL ReceiveDispenseOrder(DISPENSE_COMMAND *command)
{
    if (outcomes == sizeof orders / sizeof orders[0])
        DemoPark();
    *command = orders[outcomes];
    return RK_TRUE;
}

static RK_BOOL DispenseQuantityValid(ULONG quantity)
{
    return quantity > 0UL && quantity <= 10000UL;
}

static ULONG ExecuteDose(ULONG target, ULONG *measured)
{
    DesignPattCheck(kTaskGetRunningHandle() == dispenserTaskHandle, "single actuator owner");
    DesignPattCheck(risingEdges < 2UL && activeId == risingEdges + 1UL, "one actuation per ID");
    DesignPattCheck(WaitForLedLevel(RK_FALSE), "PA5 idle before actuation");
    GPIOA_BSRR = LED_PIN;
    DesignPattCheck(WaitForLedLevel(RK_TRUE), "PA5 rising edge");
    edgeIds[risingEdges++] = activeId;
    DesignPattLog("tick=%lu PA5 rising id=%lu target=%lu uL edges=%lu", kTickGet(), activeId,
                  target, risingEdges);
    kSleep(activeId == 1UL ? 32U : 4U);
    GPIOA_BSRR = LED_PIN << 16U;
    DesignPattCheck(WaitForLedLevel(RK_FALSE), "PA5 falling edge");
    *measured = target; /* Simulated quantity for the LED fixture. */
    DesignPattLog("tick=%lu PA5 falling id=%lu simulated=%lu uL", kTickGet(), activeId, *measured);
    return DISPENSE_OK;
}

static VOID VerifyPending(RK_ERR err, ULONG id)
{
    DesignPattCheck(id == 1UL && outcomes == 0UL, "retry original order only");
    if (err == RK_ERR_TIMEOUT)
    {
        ++timeouts;
        if (timeouts == 1UL)
        {
            DesignPattCheck(accepted == 0UL && risingEdges == 0UL, "timeout before acceptance");
            DesignPattLog("tick=%lu timeout before acceptance id=%lu edges=0", kTickGet(), id);
        }
        else
        {
            DesignPattCheck(timeouts == 2UL && accepted == 1UL && risingEdges == 1UL &&
                                !firstClosed,
                            "timeout after acceptance");
            DesignPattLog("tick=%lu timeout after acceptance id=%lu edges=1", kTickGet(), id);
        }
    }
    else
    {
        ++busyRetries;
        DesignPattCheck(timeouts == 2UL && risingEdges == 1UL && !firstClosed,
                        "abandoned invocation still open");
        DesignPattLog("tick=%lu channel busy id=%lu edges=%lu", kTickGet(), id, risingEdges);
    }
}

static VOID ReportOutcomePending(ULONG id)
{
    DesignPattLog("tick=%lu pending id=%lu; retry same quantity", kTickGet(), id);
}

static VOID AwaitManualReconciliation(DISPENSE_COMMAND const *command)
{
    DesignPattLog("manual reconciliation required id=%lu", command->transactionId);
    DesignPattCheck(RK_FALSE, "channel or protocol fault");
}

static VOID ReportDispenseOutcome(DISPENSE_REPLY const *reply)
{
    DesignPattLog("tick=%lu reply id=%lu status=%lu measured=%lu uL edges=%lu", kTickGet(),
                  reply->transactionId, reply->status, reply->measuredMicrolitres, risingEdges);
    DesignPattCheck(reply->status == expectedStatus[outcomes], "expected transaction status");
    ULONG expected = reply->status == DISPENSE_OK ? orders[outcomes].targetMicrolitres : 0UL;
    DesignPattCheck(reply->measuredMicrolitres == expected, "recorded quantity");
    if (outcomes == 0UL)
        DesignPattCheck(firstClosed && risingEdges == 1UL, "replayed reply without a second dose");
    if (++outcomes == sizeof orders / sizeof orders[0])
    {
        DesignPattCheck(timeouts == 2UL && busyRetries > 0UL && observerFinished &&
                            risingEdges == 2UL && edgeIds[0] == 1UL && edgeIds[1] == 2UL &&
                            kTickGet() - callStart > REPLY_TIMEOUT,
                        "one rising edge per valid order");
        DesignPattLog("PA5 rising edges=%lu IDs=%lu,%lu", risingEdges, edgeIds[0], edgeIds[1]);
        DemoPass();
    }
}

/* The test observer preempts the controller after reply commitment. This
 * deliberately holds the CPU beyond the original caller's wait interval. */
VOID ReplyObserverTask(VOID *argsPtr)
{
    (void)argsPtr;
    DesignPattRequire(kEventGet(OBSERVE_REPLY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER),
                      "observer wait");
    RK_QUERY_INFO info;
    DesignPattRequire(kQuery(&dispenserChannel, &info), "channel query");
    DesignPattCheck(info.data.channel.state == RK_CHANNEL_REPLIED &&
                        info.data.channel.sender == controllerTaskHandle,
                    "reply committed before dispatch");
    DesignPattLog("tick=%lu id=2 reply committed; delaying controller 22 ticks", kTickGet());
    DesignPattRequire(kBusyDelay(22U), "observer workload");
    observerFinished = RK_TRUE;
    DemoPark();
}

static RK_BOOL SameCommand_(DISPENSE_COMMAND const *leftPtr, DISPENSE_COMMAND const *rightPtr)
{
    return (leftPtr->transactionId == rightPtr->transactionId &&
            leftPtr->targetMicrolitres == rightPtr->targetMicrolitres);
}

VOID ControllerTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        DISPENSE_COMMAND command = {0};
        DISPENSE_REPLY reply = {0};
        ULONG replyBytes = 0UL;
        if (!ReceiveDispenseOrder(&command))
        {
            continue;
        }

        /* Resolve this ID before accepting another logical order. */
        while (1)
        {
            DemoParkIfFinished();
            RK_CHANNEL_ATTR call = {&command, sizeof command, &reply, sizeof reply, &replyBytes};
            callStart = kTickGet();
            DesignPattLog("tick=%lu call id=%lu target=%lu uL", callStart, command.transactionId,
                          command.targetMicrolitres);
            RK_ERR err = kChannelCall(&dispenserChannel, &call, REPLY_TIMEOUT);
            if (err == RK_ERR_SUCCESS && replyBytes == sizeof reply &&
                reply.transactionId == command.transactionId)
            {
                ReportDispenseOutcome(&reply);
                break;
            }
            if (err == RK_ERR_TIMEOUT || err == RK_ERR_CHANNEL_BUSY)
            {
                VerifyPending(err, command.transactionId);
                ReportOutcomePending(command.transactionId);
                kSleep(5U);
                continue; /* same ID, same quantity */
            }
            /* Channel or protocol fault requires operator reconciliation.
               Do not accept the next order with an unresolved outcome. */
            AwaitManualReconciliation(&command);
            break;
        }
    }
}

VOID DispenserTask(VOID *argsPtr)
{
    (void)argsPtr;
    DISPENSE_COMMAND cachedCommand = {0};
    DISPENSE_REPLY cachedReply = {0};
    RK_BOOL cacheValid = RK_FALSE;
    /* Exercise expiry while the first call is still queued. */
    kSleep(23U);

    while (1)
    {
        DemoParkIfFinished();
        DISPENSE_COMMAND command = {0};
        DISPENSE_REPLY reply = {0};
        RK_CHANNEL_CALL_DATA call;
        ULONG requestBytes = 0UL;

        DesignPattRequire(kChannelAccept(&dispenserChannel, &call, &command, sizeof command,
                                         &requestBytes, RK_WAIT_FOREVER),
                          "accept");
        ++accepted;
        activeId = command.transactionId;
        DesignPattLog("tick=%lu accepted id=%lu target=%lu uL", kTickGet(), activeId,
                      command.targetMicrolitres);
        reply.transactionId = command.transactionId;

        if (requestBytes != sizeof command || !DispenseQuantityValid(command.targetMicrolitres))
        {
            reply.status = DISPENSE_BAD_COMMAND;
        }
        else if (cacheValid && command.transactionId == cachedCommand.transactionId)
        {
            if (SameCommand_(&command, &cachedCommand))
            {
                reply = cachedReply;
                DesignPattLog("tick=%lu cached replay id=%lu", kTickGet(), activeId);
            }
            else
            {
                reply.status = DISPENSE_ID_MISMATCH;
            }
        }
        else if ((cacheValid && command.transactionId != cachedCommand.transactionId + 1UL) ||
                 (!cacheValid && command.transactionId != 1UL))
        {
            reply.status = DISPENSE_UNEXPECTED_ID;
        }
        else
        {
            /* Only this branch can operate the physical dispenser.
               ExecuteDose returns the measured quantity and terminal outcome. */
            reply.status = ExecuteDose(command.targetMicrolitres, &reply.measuredMicrolitres);
            cachedCommand = command;
            cachedReply = reply;
            cacheValid = RK_TRUE;
        }

        if (activeId == 2UL && reply.status == DISPENSE_OK)
        {
            /* Match the RK0 extended rendezvous regression: make the observer
               ready and commit the reply before releasing the scheduler lock. */
            kSchLock();
            RK_ERR wake = kEventSet(replyObserverTaskHandle, OBSERVE_REPLY);
            RK_ERR result = kChannelReply(&call, &reply, sizeof reply);
            kSchUnlock();
            DesignPattRequire(wake, "observer wake");
            DesignPattRequire(result, "reply");
        }
        else
        {
            DesignPattRequire(kChannelReply(&call, &reply, sizeof reply), "reply");
            if (activeId == 1UL && !firstClosed)
            {
                firstClosed = RK_TRUE;
                DesignPattLog("tick=%lu abandoned invocation closed id=1", kTickGet());
            }
        }
    }
}

VOID kApplicationInit(VOID)
{
    ConfigureActuator();
    INIT_TASK(ReplyObserverTask, replyObserverTask, 2U);
    INIT_TASK(ControllerTask, controllerTask, 3U);
    INIT_TASK(DispenserTask, dispenserTask, 7U);
    DesignPattRequire(kChannelInit(&dispenserChannel, &dispenserTaskHandle, SYNCH_INVOCATION),
                      "kChannelInit");
}
