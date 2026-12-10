/* SPDX-License-Identifier: Apache-2.0 */
/* Copied Exchange operations, blocking order, and atomic callbacks. */
#include <kapi.h>
#include <ktrace.h>
#include <stdio.h>

#define STACKSIZE 192U
#define WAIT_TICKS 8UL
#define TEST_EVENT RK_EVENT_1
#define RECEIVER_DONE RK_EVENT_2
#define SECOND_RECEIVER_DONE RK_EVENT_3
#define SEND_START RK_EVENT_4
#define SEND_DONE RK_EVENT_5
#define ACK_START RK_EVENT_7

RK_DECLARE_TASK(controlHandle, ControlTask, controlStack, STACKSIZE)
RK_DECLARE_TASK(receiverHandle, ReceiverTask, receiverStack, STACKSIZE)

static ULONG const firstMessage = 1UL;
static ULONG const secondMessage = 2UL;
static ULONG const thirdMessage = 3UL;
static RK_EXCHANGE mailbox;
static RK_EXCHANGE isrMailbox;
static ULONG mailboxStorage;
static ULONG isrMailboxStorage;
static RK_SEMAPHORE ack;
static UINT postCallbacks;
static UINT pendCallbacks;

static volatile RK_ERR isrBlockingPendResult;
static volatile RK_ERR isrBlockingPostResult;
static volatile RK_ERR isrPendResult;
static volatile RK_ERR isrPostResult;
static volatile RK_ERR isrOverwriteResult;
static volatile RK_ERR isrPeekResult;
static volatile ULONG isrPeekValue;
static volatile ULONG isrReceived;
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

static VOID Check_(RK_BOOL condition, CHAR const *operation)
{
    if (condition == RK_FALSE)
    {
        printf("EX FAIL %s\r\n", operation);
        Stop_();
    }
}

static VOID Expect_(RK_ERR actual, RK_ERR expected, CHAR const *operation)
{
    if (actual != expected)
    {
        printf("EX FAIL %s expected=%d actual=%d\r\n", operation, expected, actual);
        Stop_();
    }
}

static VOID ExpectMessage_(RK_EXCHANGE *exchangePtr, RK_TICK timeout,
                            ULONG expected)
{
    ULONG value = 0UL;
    Expect_(kExchangePend(exchangePtr, &value, timeout), RK_ERR_SUCCESS,
            "receive mailbox message");
    Check_((RK_BOOL)(value == expected), "received message value");
}

static VOID ExpectPeek_(ULONG expected)
{
    ULONG value = 0UL;
    Expect_(kExchangePeek(&mailbox, &value), RK_ERR_SUCCESS, "peek");
    Check_((RK_BOOL)(value == expected), "peeked message value");
}

static VOID WaitForExchange_(RK_TASK_HANDLE task, RK_TCBQ const *queue,
                              RK_BOOL timed)
{
    for (UINT i = 0U; i < 100U; ++i)
    {
        RK_CR_AREA
        RK_CR_ENTER
        RK_BOOL const waiting = (RK_BOOL)(
            (task->status == RK_PENDING_MAIL) && (task->waitingQueuePtr == queue) &&
            (kTimeoutNodeIsArmed(&task->timeoutNode) == timed));
        RK_CR_EXIT
        if (waiting)
            return;
        (void)kSleep(1UL);
    }
    Check_(RK_FALSE, "task did not wait in mailbox");
}

static VOID TestSizes_(VOID)
{
    ULONG slot[8];
    RK_EXCHANGE invalid = {0};
    Expect_(kExchangeInit(&invalid, slot, 3UL), RK_ERR_INVALID_MSG_SIZE,
            "reject invalid size");

    for (ULONG words = 1UL; words <= 8UL; words *= 2UL)
    {
        RK_EXCHANGE exchange = {0};
        ULONG input[8] = {1UL, 2UL, 3UL, 4UL, 5UL, 6UL, 7UL, 8UL};
        ULONG result[9] = {9UL};
        Expect_(kExchangeInit(&exchange, slot, words),
                RK_ERR_SUCCESS, "initialise fixed-size slot");
        Expect_(kExchangePeek(&exchange, result),
                RK_ERR_BUFFER_EMPTY, "peek at empty slot");
        Check_((RK_BOOL)(result[0] == 9UL), "empty peek preserved output");
        Expect_(kExchangePost(&exchange, input, RK_NO_WAIT),
                RK_ERR_SUCCESS, "copy input into slot");
        input[0] = 0UL;
        Expect_(kExchangePost(&exchange, input, RK_NO_WAIT),
                RK_ERR_BUFFER_FULL, "no-wait post to full slot");
        Expect_(kExchangePeek(&exchange, result),
                RK_ERR_SUCCESS, "peek copied words");
        Expect_(kExchangePend(&exchange, result, RK_NO_WAIT),
                RK_ERR_SUCCESS, "receive copied words");
        for (ULONG i = 0UL; i < words; ++i)
            Check_((RK_BOOL)(result[i] == i + 1UL), "post retained a copy");
        Check_((RK_BOOL)(result[words] == 0UL), "copy stayed within slot size");
        kTraceUnregisterObject(&exchange);
    }
}

#if defined(QEMU_MACHINE_MICROBIT)
VOID POWER_CLOCK_IRQHandler(VOID)
#else
VOID GPIO_Handler(VOID)
#endif
{
    ULONG value = 0UL;
    isrBlockingPendResult = kExchangePend(&isrMailbox, &value, WAIT_TICKS);
    isrBlockingPostResult = kExchangePost(&isrMailbox, &firstMessage, WAIT_TICKS);
    isrPostResult = kExchangePost(&isrMailbox, &firstMessage, RK_NO_WAIT);
    isrOverwriteResult = kExchangeOverwrite(&isrMailbox, &secondMessage);
    isrPeekResult = kExchangePeek(&isrMailbox, &value);
    isrPeekValue = value;
    isrPendResult = kExchangePend(&isrMailbox, &value, RK_NO_WAIT);
    isrReceived = value;
    isrDone = RK_TRUE;
}

static VOID CheckAtomic_(VOID)
{
    unsigned const previous = kEnterCR();
    kExitCR(previous);
    Check_((RK_BOOL)(previous != 0U), "callback ran inside critical section");
}

static VOID PostCallback_(RK_EXCHANGE *exchangePtr, VOID const *messagePtr,
                           VOID *context)
{
    CheckAtomic_();
    Check_((RK_BOOL)(exchangePtr == &mailbox && exchangePtr->full == RK_TRUE &&
                     context == &ack && *(ULONG const *)messagePtr == secondMessage),
           "post callback observed committed value");
    ++postCallbacks;
}

static VOID PendCallback_(RK_EXCHANGE *exchangePtr, VOID const *messagePtr,
                           VOID *context)
{
    CheckAtomic_();
    Check_((RK_BOOL)(exchangePtr == &mailbox && exchangePtr->full == RK_FALSE &&
                     context == &ack && *(ULONG const *)messagePtr == secondMessage),
           "pend callback observed consumed value");
    ++pendCallbacks;
    Expect_(kSemaphorePost(context), RK_ERR_SUCCESS, "acknowledge pend");
}

VOID ReceiverTask(VOID *args)
{
    RK_UNUSEARGS
    ExpectMessage_(&mailbox, RK_NO_WAIT, secondMessage);
    ExpectMessage_(&mailbox, RK_WAIT_FOREVER, secondMessage);
    Expect_(kEventGet(TEST_EVENT, RK_EVENT_ANY, NULL, RK_NO_WAIT),
            RK_ERR_SUCCESS, "mailbox preserved event flags");
    ExpectMessage_(&mailbox, WAIT_TICKS, firstMessage);

    ULONG value = 0UL;
    Expect_(kExchangePend(&mailbox, &value, WAIT_TICKS), RK_ERR_TIMEOUT,
            "receive deadline expired");
    Check_((RK_BOOL)(value == 0UL), "timeout preserved output");
    ExpectMessage_(&mailbox, RK_NO_WAIT, secondMessage);
    Expect_(kExchangePend(&mailbox, &value, RK_NO_WAIT), RK_ERR_BUFFER_EMPTY,
            "receive freed slot");
    Expect_(kEventSet(controlHandle, RECEIVER_DONE), RK_ERR_SUCCESS,
            "signal receiver completion");

#if (RK_CONF_DYNAMIC_TASK == ON)
    ExpectMessage_(&mailbox, RK_WAIT_FOREVER, secondMessage);
    Expect_(kEventSet(controlHandle, SECOND_RECEIVER_DONE), RK_ERR_SUCCESS,
            "second receiver received next value");
#endif

    Expect_(kEventGet(SEND_START, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "start blocking post");
    Expect_(kExchangePost(&mailbox, &secondMessage, RK_WAIT_FOREVER), RK_ERR_SUCCESS,
            "post after space becomes available");
    Expect_(kEventSet(controlHandle, SEND_DONE), RK_ERR_SUCCESS, "post completed");

    Expect_(kEventGet(ACK_START, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "start callback receive");
    ExpectMessage_(&mailbox, RK_WAIT_FOREVER, secondMessage);
    Stop_();
}

#if (RK_CONF_DYNAMIC_TASK == ON)
static VOID DynamicTask_(VOID *args)
{
    RK_UNUSEARGS
    ExpectMessage_(&mailbox, RK_WAIT_FOREVER, firstMessage);
    ExpectMessage_(&mailbox, WAIT_TICKS, secondMessage);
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
    WaitForExchange_(receiverHandle, &mailbox.waitingReceivers, RK_FALSE);
    Expect_(kTaskSpawn(&attr, &dynamicHandle), RK_ERR_SUCCESS, "spawn reader");
    WaitForExchange_(dynamicHandle, &mailbox.waitingReceivers, RK_FALSE);
    Expect_(kExchangePost(&mailbox, &firstMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "wake highest-priority reader");
    ExpectPeek_(firstMessage);
    Check_((RK_BOOL)(dynamicHandle->status == RK_READY &&
                     receiverHandle->status == RK_PENDING_MAIL),
           "peek left the second receiver waiting");
    Expect_(kTaskTerminate(&dynamicHandle), RK_ERR_TASK_INVALID_ST,
            "pending receive retains woken task");
    WaitForExchange_(dynamicHandle, &mailbox.waitingReceivers, RK_TRUE);
    Expect_(kTaskTerminate(&dynamicHandle), RK_ERR_SUCCESS, "terminate timed waiter");
    Check_((RK_BOOL)(dynamicHandle == NULL), "termination cleared handle");
    Expect_(kExchangePost(&mailbox, &secondMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "post to next receiver");
    Expect_(kEventGet(SECOND_RECEIVER_DONE, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "next receiver completed");
    Check_((RK_BOOL)(mailbox.waitingReceivers.size == 0UL), "no retained waiters");
    Expect_(kDelay(WAIT_TICKS + 1UL), RK_ERR_SUCCESS, "pass terminated wait deadline");
}
#endif

static VOID TestBlockingPost_(VOID)
{
    Expect_(kExchangePost(&mailbox, &firstMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "fill slot before blocking post");
    Expect_(kEventSet(receiverHandle, SEND_START), RK_ERR_SUCCESS, "start sender");
    WaitForExchange_(receiverHandle, &mailbox.waitingSenders, RK_FALSE);
    ExpectPeek_(firstMessage);
    Check_((RK_BOOL)(receiverHandle->waitingQueuePtr == &mailbox.waitingSenders),
           "peek left sender waiting");
    Expect_(kExchangeOverwrite(&mailbox, &thirdMessage), RK_ERR_SUCCESS,
            "replace while sender waits");
    Check_((RK_BOOL)(receiverHandle->waitingQueuePtr == &mailbox.waitingSenders),
           "overwrite left sender waiting");
    ExpectMessage_(&mailbox, RK_NO_WAIT, thirdMessage);
    Expect_(kEventGet(SEND_DONE, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "pend woke blocked sender");
    Expect_(kExchangePost(&mailbox, &thirdMessage, WAIT_TICKS), RK_ERR_TIMEOUT,
            "full mailbox timed out blocked post");
    ExpectMessage_(&mailbox, RK_NO_WAIT, secondMessage);
}

static VOID TestCallbacks_(VOID)
{
    Expect_(kSemaphoreInit(&ack, 0U, 1U, RK_WAIT_FIFO), RK_ERR_SUCCESS,
            "initialise acknowledgement");
    Expect_(kExchangeInstallCallbacks(&mailbox, PostCallback_, PendCallback_, &ack),
            RK_ERR_SUCCESS, "install callbacks");
    Expect_(kEventSet(receiverHandle, ACK_START), RK_ERR_SUCCESS,
            "start acknowledgement receiver");
    Expect_(kExchangePost(&mailbox, &secondMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "post before waiting for acknowledgement");
    ExpectPeek_(secondMessage);
    Check_((RK_BOOL)(postCallbacks == 1U && pendCallbacks == 0U),
           "peek did not acknowledge");
    Expect_(kSemaphorePend(&ack, WAIT_TICKS), RK_ERR_SUCCESS, "wait for acknowledgement");
    Check_((RK_BOOL)(pendCallbacks == 1U), "one acknowledgement from pend");
    Expect_(kExchangeOverwrite(&mailbox, &firstMessage), RK_ERR_SUCCESS, "overwrite");
    Check_((RK_BOOL)(postCallbacks == 1U), "overwrite did not run post callback");
}

VOID ControlTask(VOID *args)
{
    RK_UNUSEARGS
    TestSizes_();
    Expect_(kExchangePost(&mailbox, &firstMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "post to empty mailbox");
    Expect_(kExchangePost(&mailbox, &secondMessage, RK_NO_WAIT), RK_ERR_BUFFER_FULL,
            "post to full mailbox");
    Expect_(kExchangeOverwrite(&mailbox, &secondMessage), RK_ERR_SUCCESS,
            "overwrite full mailbox");
    ExpectMessage_(&isrMailbox, RK_NO_WAIT, firstMessage);

    /* Invoke IRQ 0 while Control is running. */
    *(volatile ULONG *)0xE000E100UL = 1UL;
    *(volatile ULONG *)0xE000E200UL = 1UL;
    RK_DSB
    RK_ISB
    Check_(isrDone, "IRQ 0 fired");
    *(volatile ULONG *)0xE000E180UL = 1UL;
    Expect_(isrBlockingPendResult, RK_ERR_INVALID_ISR_PRIMITIVE, "ISR pend cannot block");
    Expect_(isrBlockingPostResult, RK_ERR_INVALID_ISR_PRIMITIVE, "ISR post cannot block");
    Expect_(isrPostResult, RK_ERR_SUCCESS, "ISR post");
    Expect_(isrOverwriteResult, RK_ERR_SUCCESS, "ISR overwrite");
    Expect_(isrPeekResult, RK_ERR_SUCCESS, "ISR peek");
    Check_((RK_BOOL)(isrPeekValue == secondMessage), "ISR peeked value");
    Expect_(isrPendResult, RK_ERR_SUCCESS, "ISR no-wait receive");
    Check_((RK_BOOL)(isrReceived == secondMessage), "ISR received copied value");

    WaitForExchange_(receiverHandle, &mailbox.waitingReceivers, RK_FALSE);
    Expect_(kEventSet(receiverHandle, TEST_EVENT), RK_ERR_SUCCESS, "post event flag");
    Check_((RK_BOOL)(receiverHandle->status == RK_PENDING_MAIL),
           "event did not wake mailbox waiter");
    Expect_(kExchangePost(&mailbox, &firstMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "wake indefinite mailbox wait");
    Expect_(kExchangePost(&mailbox, &secondMessage, RK_NO_WAIT), RK_ERR_BUFFER_FULL,
            "slot remains full until receiver runs");
    Expect_(kExchangeOverwrite(&mailbox, &secondMessage), RK_ERR_SUCCESS,
            "replace pending message before dispatch");

    WaitForExchange_(receiverHandle, &mailbox.waitingReceivers, RK_TRUE);
    Expect_(kExchangePost(&mailbox, &firstMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "post before receive deadline");
    Expect_(kDelay(WAIT_TICKS + 1UL), RK_ERR_SUCCESS, "delay dispatch past deadline");

    WaitForExchange_(receiverHandle, &mailbox.waitingReceivers, RK_TRUE);
    Expect_(kDelay(2UL), RK_ERR_SUCCESS, "spend part of receive budget");
    Expect_(kExchangePost(&mailbox, &firstMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "wake eventual timeout waiter");
    ExpectMessage_(&mailbox, RK_NO_WAIT, firstMessage);
    WaitForExchange_(receiverHandle, &mailbox.waitingReceivers, RK_TRUE);
    Check_((RK_BOOL)(receiverHandle->timeoutNode.timeout < WAIT_TICKS),
           "retry retained original receive deadline");
    Expect_(kDelay(WAIT_TICKS + 1UL), RK_ERR_SUCCESS, "let receive expire");
    Expect_(kExchangePost(&mailbox, &secondMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "post after receive deadline");
    Expect_(kEventGet(RECEIVER_DONE, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "receiver completed");

#if (RK_CONF_DYNAMIC_TASK == ON)
    TestTermination_();
#endif
    TestBlockingPost_();
    TestCallbacks_();
    printf("EX PASS exchange mailbox\r\n");
    Stop_();
}

VOID kApplicationInit(VOID)
{
    Expect_(kExchangeInit(&mailbox, &mailboxStorage, 1UL), RK_ERR_SUCCESS,
            "initialise empty mailbox");
    Expect_(kExchangeInit(&isrMailbox, &isrMailboxStorage, 1UL), RK_ERR_SUCCESS,
            "initialise ISR mailbox");
    Expect_(kExchangePost(&isrMailbox, &firstMessage, RK_NO_WAIT), RK_ERR_SUCCESS,
            "load initial message");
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
