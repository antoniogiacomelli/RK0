/* SPDX-License-Identifier: Apache-2.0 */
/* Select multiple mailboxes with callbacks and task event flags. */
#include <kapi.h>
#include <klist.h>
#include <stdio.h>

#define STACKSIZE 192U
#define LEFT_READY RK_EVENT_1
#define RIGHT_READY RK_EVENT_2
#define LEFT_SPACE RK_EVENT_3
#define RIGHT_SPACE RK_EVENT_4
#define READY_FLAGS (LEFT_READY | RIGHT_READY)
#define SPACE_FLAGS (LEFT_SPACE | RIGHT_SPACE)
#define WAIT_TICKS RK_MS_TO_TICKS(30UL)
#define SETUP_TICKS RK_MS_TO_TICKS(1000UL)

RK_DECLARE_TASK(consumerHandle, ConsumerTask, consumerStack, STACKSIZE)
RK_DECLARE_TASK(producerHandle, ProducerTask, producerStack, STACKSIZE)
RK_DECLARE_MAILBOX(left, leftBuf, 1U)
RK_DECLARE_MAILBOX(right, rightBuf, 1U)
RK_DECLARE_MAILBOX(linked, linkedBuf, 1U)

typedef struct
{
    RK_NODE link;
    ULONG value;
} MESSAGE_NODE;

static RK_LIST pending;
static MESSAGE_NODE nodes[3];

static volatile UINT sends[2];
static volatile UINT receives[2];
static volatile UINT isrSends;
static volatile UINT isrReceives;
static volatile UINT selectGo;
static volatile UINT directGo;
static volatile UINT refillGo;
static volatile UINT refillDone;
static volatile UINT timeoutGo;
static volatile UINT timeoutDone;
volatile unsigned RK_gQemuTestForceIsr;

static ULONG const leftValue = 11UL;
static ULONG const rightValue = 22UL;
static ULONG const nextValue = 33UL;

static VOID Check_(RK_BOOL const ok, CHAR const *const wherePtr)
{
    if (ok == RK_FALSE)
    {
        printf("MC FAIL %s\r\n", wherePtr);
        while (1) { }
    }
}

static VOID Expect_(RK_ERR const actual, RK_ERR const expected,
                     CHAR const *const wherePtr)
{
    if (actual != expected)
    {
        printf("MC FAIL %s expected=%d actual=%d\r\n", wherePtr, expected, actual);
        while (1) { }
    }
}

static VOID SendNote_(RK_MAILBOX *const mboxPtr)
{
    UINT const idx = (mboxPtr == &left) ? 0U : 1U;
    sends[idx]++;
    if (kIsISR())
        isrSends++;
    Expect_(kEventSet(consumerHandle, (idx == 0U) ? LEFT_READY : RIGHT_READY),
            RK_ERR_SUCCESS, "send notification");
}

static VOID RecvNote_(RK_MAILBOX *const mboxPtr)
{
    UINT const idx = (mboxPtr == &left) ? 0U : 1U;
    receives[idx]++;
    if (kIsISR())
        isrReceives++;
    Expect_(kEventSet(producerHandle, (idx == 0U) ? LEFT_SPACE : RIGHT_SPACE),
            RK_ERR_SUCCESS, "receive notification");
}

/* Re-arm a one-word mailbox with the next node of an application-owned list
 * during the consuming receive callback. */
static VOID AdvanceHead_(RK_MAILBOX *const mboxPtr)
{
    RK_NODE *removedPtr = NULL;
    Expect_(kListRemoveHead(&pending, &removedPtr), RK_ERR_SUCCESS, "remove pending head");
    mboxPtr->nItems = pending.size;
    if (pending.size != 0UL)
    {
        MESSAGE_NODE *headPtr = K_GET_CONTAINER_ADDR(pending.listDummy.nextPtr,
                                                 MESSAGE_NODE, link);
        Expect_(kMailboxSend(mboxPtr, &headPtr, RK_NO_WAIT), RK_ERR_SUCCESS, "publish next head");
    }
#if (RK_CONF_ERR_CHECK == ON)
    else
    {
        Expect_(kMailboxDeinit(mboxPtr), RK_ERR_TASK_INVALID_ST, "retain active callback");
    }
#endif
}

static VOID CheckLinked_(VOID)
{
    Expect_(kListInit(&pending), RK_ERR_SUCCESS, "initialise linked list");
    Expect_(kMailboxInit(&linked, linkedBuf, 1UL, consumerHandle), RK_ERR_SUCCESS,
            "linked mailbox");
    Expect_(kMboxInstallRecvCbk(&linked, AdvanceHead_), RK_ERR_SUCCESS, "advance callback");
    for (ULONG i = 0UL; i < 3UL; i++)
    {
        nodes[i].value = i;
        Expect_(kListAddTail(&pending, &nodes[i].link), RK_ERR_SUCCESS, "append node");
        linked.nItems = pending.size;
    }
    MESSAGE_NODE *headPtr = &nodes[0];
    Expect_(kMailboxSend(&linked, &headPtr, RK_NO_WAIT), RK_ERR_SUCCESS, "publish initial head");
    for (ULONG i = 0UL; i < 3UL; i++)
    {
        RK_QUERY_INFO query;
        Expect_(kMailboxQuery(&linked, &query), RK_ERR_SUCCESS, "query linked list");
        Check_((RK_BOOL)((query.data.mailbox.nItems == 3UL - i) &&
                         (query.data.mailbox.full == RK_TRUE) &&
                         (query.data.mailbox.recvNotifyCbk == AdvanceHead_)), "linked count");
        MESSAGE_NODE *mesgPtr = NULL;
        Expect_(kMailboxRecv(&linked, &mesgPtr, RK_NO_WAIT), RK_ERR_SUCCESS, "consume list node");
        Check_((RK_BOOL)((mesgPtr == &nodes[i]) && (mesgPtr->value == i) &&
                         (pending.size == 2UL - i) &&
                         (linked.nItems == pending.size)), "head advanced during receive");
    }
    Expect_(kMailboxPeek(&linked, &headPtr), RK_ERR_BUFFER_EMPTY, "linked mailbox drained");
    Expect_(kMailboxDeinit(&linked), RK_ERR_SUCCESS, "destroy drained linked mailbox");
}

static VOID WaitFlag_(volatile UINT const *const flagPtr)
{
    RK_TICK const deadline = K_TICK_ADD(kTickGet(), SETUP_TICKS);
    while (*flagPtr == 0U)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(deadline)), "phase wait");
        kSleep(1UL);
    }
}

static VOID Stop_(VOID)
{
    while (1)
        kSleep(RK_MS_TO_TICKS(1000UL));
}

int main(void)
{
    kCoreInit();
    kInit();
    while (1) { }
}

VOID kApplicationInit(VOID)
{
    Expect_(kTaskInit(&consumerHandle, ConsumerTask, RK_NO_ARGS, "consumer",
                       consumerStack, STACKSIZE, 2U, RK_PREEMPT), RK_ERR_SUCCESS,
            "consumer task");
    Expect_(kTaskInit(&producerHandle, ProducerTask, RK_NO_ARGS, "producer",
                       producerStack, STACKSIZE, 5U, RK_PREEMPT), RK_ERR_SUCCESS,
            "producer task");
    Expect_(kMailboxInit(&left, leftBuf, 1UL, consumerHandle), RK_ERR_SUCCESS,
            "left mailbox");
    Expect_(kMailboxInit(&right, rightBuf, 1UL, consumerHandle), RK_ERR_SUCCESS,
            "right mailbox");
}

VOID ConsumerTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG value = 0UL;
    RK_TASK_EVENT flags = 0UL;

    Expect_(kMailboxSend(&left, &leftValue, RK_NO_WAIT), RK_ERR_SUCCESS, "preinstall send");
    Expect_(kMailboxRecv(&left, &value, RK_NO_WAIT), RK_ERR_SUCCESS, "preinstall receive");
    Check_((RK_BOOL)((sends[0] == 0U) && (receives[0] == 0U)), "callbacks initially absent");
    Expect_(kMboxInstallSendCbk(&left, SendNote_), RK_ERR_SUCCESS, "left send callback");
    Expect_(kMboxInstallRecvCbk(&left, RecvNote_), RK_ERR_SUCCESS, "left receive callback");
    Expect_(kMboxInstallSendCbk(&right, SendNote_), RK_ERR_SUCCESS, "right send callback");
    Expect_(kMboxInstallRecvCbk(&right, RecvNote_), RK_ERR_SUCCESS, "right receive callback");

    selectGo = 1U;
    Expect_(kEventGet(READY_FLAGS, RK_EVENT_ANY, &flags, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "select mailboxes");
    Check_((RK_BOOL)((flags & READY_FLAGS) == READY_FLAGS), "both mailbox notifications");
    Expect_(kMailboxRecv(&left, &value, RK_NO_WAIT), RK_ERR_SUCCESS, "selected left");
    Check_((RK_BOOL)(value == leftValue), "left committed value");
    Expect_(kMailboxRecv(&right, &value, RK_NO_WAIT), RK_ERR_SUCCESS, "selected right");
    Check_((RK_BOOL)(value == rightValue), "right committed value");
    Check_((RK_BOOL)((sends[0] == 1U) && (sends[1] == 1U) &&
                     (receives[0] == 1U) && (receives[1] == 1U)), "one callback per operation");

    directGo = 1U;
    Expect_(kMailboxRecv(&left, &value, RK_WAIT_FOREVER), RK_ERR_SUCCESS, "direct receive");
    Check_((RK_BOOL)((value == nextValue) && (sends[0] == 2U) && (receives[0] == 2U)),
           "direct callbacks committed");
#if defined(RK_QEMU_UNIT_TEST)
    Check_((RK_BOOL)((isrSends == 1U) && (isrReceives == 1U)), "ISR callback context");
#endif

    Expect_(kMailboxSend(&right, &rightValue, RK_NO_WAIT), RK_ERR_SUCCESS, "seed refill");
    refillGo = 1U;
    RK_TICK const deadline = K_TICK_ADD(kTickGet(), SETUP_TICKS);
    while (producerHandle->waitingQueuePtr != &right.waitingSenders)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(deadline)), "sender parked");
        kSleep(1UL);
    }
    Check_((RK_BOOL)(sends[1] == 2U), "blocked send has no callback yet");
    Expect_(kMailboxRecv(&right, &value, RK_NO_WAIT), RK_ERR_SUCCESS, "admit sender");
    Check_((RK_BOOL)((value == rightValue) && (sends[1] == 3U) &&
                     (receives[1] == 2U)), "admission notifies before sender resumes");
    Expect_(kMailboxRecv(&right, &value, RK_NO_WAIT), RK_ERR_SUCCESS, "consume refill");
    Check_((RK_BOOL)((value == nextValue) && (receives[1] == 3U)), "refill payload");
    WaitFlag_(&refillDone);

    Expect_(kMailboxSend(&left, &leftValue, RK_NO_WAIT), RK_ERR_SUCCESS, "seed timeout");
    timeoutGo = 1U;
    WaitFlag_(&timeoutDone);
    Check_((RK_BOOL)(sends[0] == 3U), "timed out send has no callback");
    Expect_(kMailboxRecv(&left, &value, RK_NO_WAIT), RK_ERR_SUCCESS, "consume after timeout");
    Check_((RK_BOOL)(value == leftValue), "timeout preserves message");
    Expect_(kMailboxRecv(&left, &value, WAIT_TICKS), RK_ERR_TIMEOUT, "receive timeout");
    Check_((RK_BOOL)(receives[0] == 3U), "timed out receive has no callback");

    Expect_(kMboxInstallSendCbk(&right, NULL), RK_ERR_SUCCESS, "remove send callback");
    Expect_(kMboxInstallRecvCbk(&right, NULL), RK_ERR_SUCCESS, "remove receive callback");
    Expect_(kMailboxSend(&right, &rightValue, RK_NO_WAIT), RK_ERR_SUCCESS, "send after removal");
    Expect_(kMailboxRecv(&right, &value, RK_NO_WAIT), RK_ERR_SUCCESS, "receive after removal");
    Check_((RK_BOOL)((sends[1] == 3U) && (receives[1] == 3U)), "removed callbacks silent");

    Expect_(kMailboxDeinit(&left), RK_ERR_SUCCESS, "destroy left");
    Expect_(kMailboxInit(&left, leftBuf, 1UL, consumerHandle), RK_ERR_SUCCESS,
            "reinitialise left");
    Expect_(kMailboxSend(&left, &leftValue, RK_NO_WAIT), RK_ERR_SUCCESS, "send reinitialised");
    Expect_(kMailboxRecv(&left, &value, RK_NO_WAIT), RK_ERR_SUCCESS, "receive reinitialised");
    Check_((RK_BOOL)((sends[0] == 3U) && (receives[0] == 3U)), "reinitialisation clears callbacks");
    Expect_(kMailboxDeinit(&left), RK_ERR_SUCCESS, "destroy reinitialised left");
    Expect_(kMailboxDeinit(&right), RK_ERR_SUCCESS, "destroy right");
    CheckLinked_();
    printf("MC PASS mailbox callbacks and event selection\r\n");
    Stop_();
}

VOID ProducerTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG value = 0UL;
    WaitFlag_(&selectGo);
    Check_((RK_BOOL)(consumerHandle->status == RK_SLEEPING_EV_FLAG), "consumer waits on events");

    /* Commit two operations before the consumer can act on the first flag. */
    RK_CR_AREA
    RK_CR_ENTER
    Expect_(kMailboxSend(&left, &leftValue, RK_NO_WAIT), RK_ERR_SUCCESS, "send left");
    Expect_(kMailboxOverwrite(&right, &rightValue), RK_ERR_SUCCESS, "overwrite right");
    Expect_(kMailboxPeek(&right, &value), RK_ERR_SUCCESS, "peek right");
    Expect_(kMailboxSend(&left, &nextValue, RK_NO_WAIT), RK_ERR_BUFFER_FULL, "failed full send");
    Check_((RK_BOOL)((sends[0] == 1U) && (sends[1] == 1U) &&
                     (receives[0] == 0U) && (receives[1] == 0U)), "peek and failed send silent");
    RK_CR_EXIT
    Expect_(kEventGet(SPACE_FLAGS, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "receive notifications");

    WaitFlag_(&directGo);
    Check_((RK_BOOL)(consumerHandle->waitingQueuePtr == &left.waitingReceivers),
           "direct receiver parked");
    RK_CR_ENTER
    RK_gQemuTestForceIsr = 1U;
    Expect_(kMailboxOverwrite(&left, &nextValue), RK_ERR_SUCCESS, "ISR direct delivery");
    RK_gQemuTestForceIsr = 0U;
    RK_CR_EXIT

    WaitFlag_(&refillGo);
    Expect_(kMailboxSend(&right, &nextValue, RK_WAIT_FOREVER), RK_ERR_SUCCESS,
            "admitted blocked sender");
    Check_((RK_BOOL)(sends[1] == 3U), "no duplicate on sender resumption");
    refillDone = 1U;

    WaitFlag_(&timeoutGo);
    Expect_(kMailboxSend(&left, &nextValue, WAIT_TICKS), RK_ERR_TIMEOUT,
            "blocked send timeout");
    timeoutDone = 1U;
    Stop_();
}
