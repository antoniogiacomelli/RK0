/* SPDX-License-Identifier: Apache-2.0 */
/* Public Exchange Mailbox delivery, overwrite, and timeout ordering. */
#include <kapi.h>
#include <stdio.h>

#define STACKSIZE 192U
#define WAIT_TICKS 8UL
#define TEST_EVENT RK_EVENT_1
#define RECEIVER_DONE RK_EVENT_2
#define SECOND_RECEIVER_DONE RK_EVENT_3

RK_DECLARE_TASK(controlHandle, ControlTask, controlStack, STACKSIZE)
RK_DECLARE_TASK(receiverHandle, ReceiverTask, receiverStack, STACKSIZE)

static ULONG firstMessage = 1UL;
static ULONG secondMessage = 2UL;
static RK_EXCHANGE mailbox;
static RK_EXCHANGE isrMailbox;
static volatile RK_ERR isrBlockingPendResult;
static volatile RK_ERR isrPendResult;
static volatile RK_ERR isrPostResult;
static volatile RK_ERR isrOverwriteResult;
static VOID *volatile isrDisplacedPtr;
static VOID *volatile isrReceivedPtr;
static volatile RK_BOOL isrDone;

#if (RK_CONF_DYNAMIC_TASK == ON)
static RK_MEM_PARTITION stackPool;
static RK_STACK dynamicStack[STACKSIZE] K_ALIGN(8);
#endif

static VOID Stop_(VOID)
{
    while (1)
        (void)kSleep(RK_MS_TO_TICKS(1000UL));
}

static VOID Check_(RK_BOOL const condition, CHAR const *const operation)
{
    if (condition == RK_FALSE)
    {
        printf("TM FAIL %s\r\n", operation);
        Stop_();
    }
}

static VOID Expect_(RK_ERR const actual, RK_ERR const expected,
                     CHAR const *const operation)
{
    if (actual != expected)
    {
        printf("TM FAIL %s expected=%d actual=%d\r\n", operation, expected, actual);
        Stop_();
    }
}

static VOID ExpectMessage_(RK_EXCHANGE *const exchangePtr,
                            RK_TICK const timeout, VOID *const expectedPtr)
{
    VOID *messagePtr = NULL;
    Expect_(kExchangePend(exchangePtr, &messagePtr, timeout), RK_ERR_SUCCESS,
            "receive mailbox message");
    Check_((RK_BOOL)(messagePtr == expectedPtr), "received message identity");
}

static VOID WaitForPend_(RK_TASK_HANDLE const taskHandle, RK_BOOL const timed)
{
    for (UINT i = 0U; i < 100U; ++i)
    {
        RK_CR_AREA
        RK_CR_ENTER
        RK_BOOL const waiting = (RK_BOOL)(
            (taskHandle->status == RK_PENDING_MAIL) &&
            (kTimeoutNodeIsArmed(&taskHandle->timeoutNode) == timed));
        RK_CR_EXIT
        if (waiting)
            return;
        (void)kSleep(1UL);
    }
    Check_(RK_FALSE, "task did not wait in mailbox");
}

#if defined(QEMU_MACHINE_MICROBIT)
VOID POWER_CLOCK_IRQHandler(VOID)
#else
VOID GPIO_Handler(VOID)
#endif
{
    VOID *messagePtr = NULL;
    isrBlockingPendResult = kExchangePend(&isrMailbox, &messagePtr, WAIT_TICKS);
    isrPostResult = kExchangePost(&isrMailbox, &firstMessage);
    isrOverwriteResult =
        kExchangeOverwrite(&isrMailbox, &secondMessage, &messagePtr);
    isrDisplacedPtr = messagePtr;
    isrPendResult = kExchangePend(&isrMailbox, &messagePtr, RK_NO_WAIT);
    isrReceivedPtr = messagePtr;
    isrDone = RK_TRUE;
}

VOID ReceiverTask(VOID *args)
{
    RK_UNUSEARGS
    ExpectMessage_(&mailbox, RK_NO_WAIT, &secondMessage);
    ExpectMessage_(&mailbox, RK_WAIT_FOREVER, &firstMessage);
    ExpectMessage_(&mailbox, RK_NO_WAIT, &secondMessage);
    Expect_(kEventGet(TEST_EVENT, RK_EVENT_ANY, NULL, RK_NO_WAIT),
            RK_ERR_SUCCESS, "mailbox preserved event flags");
    ExpectMessage_(&mailbox, WAIT_TICKS, &firstMessage);

    VOID *messagePtr = &firstMessage;
    Expect_(kExchangePend(&mailbox, &messagePtr, WAIT_TICKS), RK_ERR_TIMEOUT,
            "receive deadline expired");
    Check_((RK_BOOL)(messagePtr == &firstMessage), "timeout preserved output");
    ExpectMessage_(&mailbox, RK_NO_WAIT, &secondMessage);
    Expect_(kExchangePend(&mailbox, &messagePtr, RK_NO_WAIT), RK_ERR_BUFFER_EMPTY,
            "receive freed slot");
    Expect_(kEventSet(controlHandle, RECEIVER_DONE), RK_ERR_SUCCESS,
            "signal receiver completion");
#if (RK_CONF_DYNAMIC_TASK == ON)
    ExpectMessage_(&mailbox, RK_WAIT_FOREVER, &secondMessage);
    Expect_(kEventSet(controlHandle, SECOND_RECEIVER_DONE), RK_ERR_SUCCESS,
            "lower-priority receiver completed");
#endif
    Stop_();
}

#if (RK_CONF_DYNAMIC_TASK == ON)
static VOID DynamicTask_(VOID *args)
{
    RK_UNUSEARGS
    ExpectMessage_(&mailbox, RK_WAIT_FOREVER, &firstMessage);
    ExpectMessage_(&mailbox, WAIT_TICKS, &secondMessage);
    Check_(RK_FALSE, "terminated receiver resumed");
}

static VOID TestTermination_(VOID)
{
    RK_TASK_HANDLE dynamicHandle = NULL;
    RK_DYNAMIC_TASK_ATTR attr = {
        DynamicTask_, RK_NO_ARGS, "Dynamic", 4U, RK_PREEMPT, &stackPool
    };
    Expect_(kMemPartitionInit(&stackPool, dynamicStack, sizeof(dynamicStack), 1UL),
            RK_ERR_SUCCESS, "initialise stack pool");
    WaitForPend_(receiverHandle, RK_FALSE);
    Expect_(kTaskSpawn(&attr, &dynamicHandle), RK_ERR_SUCCESS, "spawn receiver");
    WaitForPend_(dynamicHandle, RK_FALSE);
    Expect_(kExchangePost(&mailbox, &firstMessage), RK_ERR_SUCCESS,
            "deliver to highest-priority waiter");
    Expect_(kTaskTerminate(&dynamicHandle), RK_ERR_TASK_INVALID_ST,
            "delivered message retains receiver");
    Expect_(kExchangePost(&mailbox, &secondMessage), RK_ERR_SUCCESS,
            "deliver to next waiter");
    WaitForPend_(dynamicHandle, RK_TRUE);
    Expect_(kTaskTerminate(&dynamicHandle), RK_ERR_SUCCESS, "terminate timed waiter");
    Check_((RK_BOOL)(dynamicHandle == NULL), "termination cleared handle");
    Expect_(kEventGet(SECOND_RECEIVER_DONE, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "both waiters received their messages");
    Check_((RK_BOOL)(mailbox.waitingReceivers.size == 0UL), "no retained waiters");
    Expect_(kDelay(WAIT_TICKS + 1UL), RK_ERR_SUCCESS, "pass terminated wait deadline");
}
#endif

VOID ControlTask(VOID *args)
{
    RK_UNUSEARGS
    VOID *displacedPtr = &firstMessage;
    Expect_(kExchangePost(&mailbox, &firstMessage), RK_ERR_SUCCESS,
            "post to empty mailbox");
    Expect_(kExchangePost(&mailbox, &secondMessage), RK_ERR_BUFFER_FULL,
            "post to full mailbox");
    Expect_(kExchangeOverwrite(&mailbox, &secondMessage, &displacedPtr),
            RK_ERR_SUCCESS, "overwrite full mailbox");
    Check_((RK_BOOL)(displacedPtr == &firstMessage), "returned displaced message");
    Expect_(kExchangeOverwrite(&mailbox, &secondMessage, &displacedPtr),
            RK_ERR_SUCCESS, "post the same reference");
    Check_((RK_BOOL)(displacedPtr == NULL), "same reference stayed pending");
    ExpectMessage_(&isrMailbox, RK_NO_WAIT, &firstMessage);

    /* Invoke IRQ 0 while Control is running. */
    *(volatile ULONG *)0xE000E100UL = 1UL;
    *(volatile ULONG *)0xE000E200UL = 1UL;
    RK_DSB
    RK_ISB
    Check_(isrDone, "IRQ 0 fired");
    *(volatile ULONG *)0xE000E180UL = 1UL;
    Expect_(isrBlockingPendResult, RK_ERR_INVALID_ISR_PRIMITIVE, "ISR cannot block");
    Expect_(isrPostResult, RK_ERR_SUCCESS, "ISR post");
    Expect_(isrOverwriteResult, RK_ERR_SUCCESS, "ISR overwrite");
    Check_((RK_BOOL)(isrDisplacedPtr == &firstMessage), "ISR displaced message");
    Expect_(isrPendResult, RK_ERR_SUCCESS, "ISR no-wait receive");
    Check_((RK_BOOL)(isrReceivedPtr == &secondMessage), "ISR received reference");

    WaitForPend_(receiverHandle, RK_FALSE);
    Expect_(kEventSet(receiverHandle, TEST_EVENT), RK_ERR_SUCCESS, "post event flag");
    Check_((RK_BOOL)(receiverHandle->status == RK_PENDING_MAIL),
           "event did not wake mailbox waiter");
    Expect_(kExchangeOverwrite(&mailbox, &firstMessage, &displacedPtr),
            RK_ERR_SUCCESS, "wake indefinite mailbox wait");
    Check_((RK_BOOL)(displacedPtr == NULL), "empty slot displaced nothing");
    Expect_(kExchangeOverwrite(&mailbox, &secondMessage, &displacedPtr),
            RK_ERR_SUCCESS, "store next message before recipient dispatch");
    Check_((RK_BOOL)(displacedPtr == NULL), "delivered reference left the slot empty");

    WaitForPend_(receiverHandle, RK_TRUE);
    Expect_(kExchangePost(&mailbox, &firstMessage), RK_ERR_SUCCESS,
            "post before receive deadline");
    Expect_(kDelay(WAIT_TICKS + 1UL), RK_ERR_SUCCESS, "delay dispatch past deadline");

    WaitForPend_(receiverHandle, RK_TRUE);
    Expect_(kDelay(WAIT_TICKS + 1UL), RK_ERR_SUCCESS, "let receive expire");
    Expect_(kExchangePost(&mailbox, &secondMessage), RK_ERR_SUCCESS,
            "post after receive deadline");
    Expect_(kEventGet(RECEIVER_DONE, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "receiver completed");

#if (RK_CONF_DYNAMIC_TASK == ON)
    TestTermination_();
#endif
    printf("EX PASS exchange mailbox\r\n");
    Stop_();
}

VOID kApplicationInit(VOID)
{
    Expect_(kExchangeInit(&mailbox, NULL), RK_ERR_SUCCESS, "initialise empty mailbox");
    Expect_(kExchangeInit(&isrMailbox, &firstMessage), RK_ERR_SUCCESS,
            "initialise mailbox with a message");
    Expect_(kTaskInit(&controlHandle, ControlTask, RK_NO_ARGS, "Control",
                      controlStack, STACKSIZE, 2U, RK_PREEMPT),
            RK_ERR_SUCCESS, "initialise Control");
    Expect_(kTaskInit(&receiverHandle, ReceiverTask, RK_NO_ARGS, "Receive",
                      receiverStack, STACKSIZE, 5U, RK_PREEMPT),
            RK_ERR_SUCCESS, "initialise Receive");
}

int main(void)
{
    kCoreInit();
    kInit();
    return (0);
}
