/* SPDX-License-Identifier: Apache-2.0 */
/* Single-slot mailbox delivery, ownership and transitive priority inheritance. */
#include <kapi.h>
#include <stdio.h>

#define STACKSIZE 192U
#define H_PRIO 2U
#define M_PRIO 5U
#define A_PRIO 10U
#define B_PRIO 13U
#define WAIT_TICKS RK_MS_TO_TICKS(80UL)
#define SETUP_TICKS RK_MS_TO_TICKS(1000UL)

RK_DECLARE_TASK(hHandle, HTask, hStack, STACKSIZE)
RK_DECLARE_DYNAMIC_TASK(mHandle, MTask)
RK_DECLARE_DYNAMIC_TASK(aHandle, ATask)
RK_DECLARE_TASK(bHandle, BTask, bStack, STACKSIZE)
RK_DECLARE_DYNAMIC_STACK_POOL(stackPool, dynamicStacks, 2U, STACKSIZE)

RK_DECLARE_MAILBOX(publicMailbox, publicBuf, 2U)
RK_DECLARE_MAILBOX(ownedMailbox, ownedBuf, 1U)
RK_DECLARE_MAILBOX(downstreamMailbox, downstreamBuf, 1U)
static RK_CHANNEL channel;
static ULONG const publicFirstBuf[2] = {0x12345678UL, 0x9ABCDEF0UL};
static ULONG const publicSecondBuf[2] = {0xABCDEF01UL, 0x13572468UL};
static ULONG const initialMesg = 0x1111UL;
static ULONG const replacementMesg = 0x2222UL;
static ULONG const highMesg = 0x3333UL;
static ULONG const mediumMesg = 0x4444UL;
static ULONG const request = 0x5555UL;
static ULONG const reply = 0x6666UL;

static volatile UINT publicReceiveGo;
static volatile UINT publicSendGo;
static volatile UINT publicTimeoutGo;
static volatile UINT publicTimeoutDone;
static volatile UINT chainGo;
static volatile UINT chainActive;
static volatile UINT highTimedOut;
static volatile UINT highRetry;
static volatile UINT highDone;
static volatile UINT mediumDone;
static volatile UINT bReplyDone;
static volatile UINT mailboxChainActive;
static volatile UINT mailboxChainTimedOut;
static volatile UINT downstreamDone;
static volatile UINT ownerDone;
volatile unsigned RK_gQemuTestForceIsr;

#if (RK_CONF_DYNAMIC_OBJECTS == ON) && (RK_CONF_DYNAMIC_MAILBOXES_MAX > 0U)
static RK_MAILBOX_HANDLE dynamicMailbox;
static ULONG dynamicBuf;
static volatile UINT dynamicReceiveGo;
#endif

static VOID Check_(RK_BOOL const ok, CHAR const *const wherePtr)
{
    if (ok == RK_FALSE)
    {
        printf("MB FAIL %s\r\n", wherePtr);
        while (1) { }
    }
}

static VOID Expect_(RK_ERR const actual, RK_ERR const expected,
                     CHAR const *const wherePtr)
{
    if (actual != expected)
    {
        printf("MB FAIL %s expected=%d actual=%d\r\n", wherePtr, expected, actual);
        while (1) { }
    }
}

static VOID WaitFlag_(volatile UINT const *const flagPtr)
{
    RK_TICK const deadline = K_TICK_ADD(kTickGet(), SETUP_TICKS);
    while (*flagPtr == 0U)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(deadline)), "wait for phase");
        kSleep(1UL);
    }
}

static VOID WaitQueued_(RK_TASK_HANDLE const taskHandle, RK_TCBQ const *const queuePtr)
{
    RK_TICK const deadline = K_TICK_ADD(kTickGet(), SETUP_TICKS);
    while (taskHandle->waitingQueuePtr != queuePtr)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(deadline)), "wait for queued task");
        kSleep(1UL);
    }
}

static VOID ExpectChain_(RK_PRIO const prio, CHAR const *const wherePtr)
{
    if ((channel.state != RK_CHANNEL_ACTIVE) ||
        (RK_TASK_PRIO(aHandle) != prio) || (RK_TASK_PRIO(bHandle) != prio))
    {
        printf("MB FAIL %s A=%u B=%u expected=%u state=%u\r\n", wherePtr,
               (UINT)RK_TASK_PRIO(aHandle), (UINT)RK_TASK_PRIO(bHandle),
               (UINT)prio, (UINT)channel.state);
        while (1) { }
    }
}

static VOID ExpectPublic_(ULONG const *const actualBufPtr, ULONG const *const expectedBufPtr)
{
    Check_((RK_BOOL)((actualBufPtr[0] == expectedBufPtr[0]) && (actualBufPtr[1] == expectedBufPtr[1])),
           "public message payload");
}

static VOID Stop_(VOID)
{
    while (1)
        kSleep(RK_MS_TO_TICKS(1000UL));
}

#if (RK_CONF_DYNAMIC_OBJECTS == ON)
static VOID CheckDynamic_(VOID)
{
    RK_MAILBOX_HANDLE obj = NULL;
    ULONG buf = 0UL;
#if (RK_CONF_DYNAMIC_MAILBOXES_MAX > 0U)
    RK_MAILBOX_HANDLE objects[RK_CONF_DYNAMIC_MAILBOXES_MAX];
    ULONG bufs[RK_CONF_DYNAMIC_MAILBOXES_MAX];
#if (RK_CONF_ERR_CHECK == ON)
    for (UINT i = 0U; i < RK_CONF_DYNAMIC_MAILBOXES_MAX + 1U; i++)
    {
        Expect_(kMailboxCreate(&obj, &buf, 3UL, NULL), RK_ERR_INVALID_MSG_SIZE,
                "invalid create recycles block");
        Check_((RK_BOOL)(obj == NULL), "failed create clears handle");
    }
#endif
    for (UINT i = 0U; i < RK_CONF_DYNAMIC_MAILBOXES_MAX; i++)
        Expect_(kMailboxCreate(&objects[i], &bufs[i], 1UL, hHandle),
                RK_ERR_SUCCESS, "allocate mailbox");
    Expect_(kMailboxCreate(&obj, &buf, 1UL, NULL), RK_ERR_MEM_EMPTY, "pool exhausted");
    Check_((RK_BOOL)(hHandle->ownedMailboxList.size == RK_CONF_DYNAMIC_MAILBOXES_MAX),
           "dynamic receiver bindings");
#if (RK_CONF_ERR_CHECK == ON)
    obj = &publicMailbox;
    Expect_(kMailboxDestroy(&obj), RK_ERR_MEM_FREE, "reject static object");
    Check_((RK_BOOL)(obj == &publicMailbox), "static handle preserved");
    Expect_(kMailboxDeinit(objects[0]), RK_ERR_INVALID_OBJ, "reject dynamic deinit");
#endif
    Expect_(kMailboxSend(objects[0], &initialMesg, RK_NO_WAIT), RK_ERR_SUCCESS,
            "fill dynamic object");
    Expect_(kMailboxDestroy(&objects[0]), RK_ERR_TASK_INVALID_ST, "occupied dynamic object");
    Expect_(kMailboxRecv(objects[0], &buf, RK_NO_WAIT), RK_ERR_SUCCESS,
            "drain dynamic object");
    Check_((RK_BOOL)(buf == initialMesg), "dynamic message");
    for (UINT i = 0U; i < RK_CONF_DYNAMIC_MAILBOXES_MAX; i++)
    {
        Expect_(kMailboxDestroy(&objects[i]), RK_ERR_SUCCESS, "destroy allocated mailbox");
        Check_((RK_BOOL)(objects[i] == NULL), "destroy clears handle");
    }
    Check_((RK_BOOL)(hHandle->ownedMailboxList.size == 0UL), "dynamic owner released");
    Expect_(kMailboxCreate(&dynamicMailbox, &dynamicBuf, 1UL, NULL),
            RK_ERR_SUCCESS, "reuse mailbox pool");
    dynamicReceiveGo = 1U;
    Expect_(kMailboxRecv(dynamicMailbox, &buf, RK_WAIT_FOREVER), RK_ERR_SUCCESS,
            "receive completes after dynamic destroy");
    Check_((RK_BOOL)((buf == initialMesg) && (dynamicMailbox == NULL)),
           "direct delivery survives block release");
#else
    Expect_(kMailboxCreate(&obj, &buf, 1UL, NULL), RK_ERR_MEM_EMPTY,
            "zero-capacity pool");
    Check_((RK_BOOL)(obj == NULL), "zero-capacity handle");
#endif
}
#endif

int main(void)
{
    kCoreInit();
    kInit();
    while (1) { }
}

VOID kApplicationInit(VOID)
{
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
    Expect_(kObjPartitionsInit(), RK_ERR_SUCCESS, "dynamic partitions");
#endif
    Expect_(kTaskInit(&hHandle, HTask, RK_NO_ARGS, "H", hStack,
                       STACKSIZE, H_PRIO, RK_PREEMPT), RK_ERR_SUCCESS, "task H");
    Expect_(kMemPartitionInit(&stackPool, dynamicStacks, sizeof(dynamicStacks[0]), 2UL),
            RK_ERR_SUCCESS, "dynamic stack pool");
    RK_DYNAMIC_TASK_ATTR const mAttr = {MTask, RK_NO_ARGS, "M", M_PRIO,
                                      RK_PREEMPT, &stackPool};
    RK_DYNAMIC_TASK_ATTR const aAttr = {ATask, RK_NO_ARGS, "A", A_PRIO,
                                      RK_PREEMPT, &stackPool};
    Expect_(kTaskSpawn(&mAttr, &mHandle), RK_ERR_SUCCESS, "task M");
    Expect_(kTaskSpawn(&aAttr, &aHandle), RK_ERR_SUCCESS, "task A");
    Expect_(kTaskInit(&bHandle, BTask, RK_NO_ARGS, "B", bStack,
                       STACKSIZE, B_PRIO, RK_PREEMPT), RK_ERR_SUCCESS, "task B");
    Expect_(kChannelInit(&channel, &bHandle, SYNCH_INVOCATION), RK_ERR_SUCCESS,
            "bind B channel");
#if (RK_CONF_ERR_CHECK == ON)
    Expect_(kMailboxInit(&publicMailbox, publicBuf, 3UL, NULL),
            RK_ERR_INVALID_MSG_SIZE, "invalid message size");
    Expect_(kMailboxInit(&publicMailbox, (BYTE *)publicBuf + 1U, 1UL, NULL),
            RK_ERR_INVALID_PARAM, "unaligned mailbox storage");
#endif
    Expect_(kMailboxInit(&publicMailbox, publicBuf, 2UL, NULL),
            RK_ERR_SUCCESS, "public mailbox");
    Expect_(kMailboxInit(&ownedMailbox, ownedBuf, 1UL, aHandle),
            RK_ERR_SUCCESS, "owned mailbox");
    Expect_(kMailboxInit(&downstreamMailbox, downstreamBuf, 1UL, bHandle),
            RK_ERR_SUCCESS, "downstream mailbox");
    Expect_(kMailboxSend(&ownedMailbox, &initialMesg, RK_NO_WAIT),
            RK_ERR_SUCCESS, "seed owned mailbox");
    Expect_(kMailboxSend(&downstreamMailbox, &initialMesg, RK_NO_WAIT),
            RK_ERR_SUCCESS, "seed downstream mailbox");
}

VOID HTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG dataBuf[2] = {0UL};
    ULONG word = 0UL;
    RK_QUERY_INFO query;

#if (RK_CONF_DYNAMIC_OBJECTS == ON)
    CheckDynamic_();
#endif
    Expect_(kTaskTerminate(&aHandle), RK_ERR_TASK_INVALID_ST, "retain bound owner");
    Expect_(kMailboxQuery(&publicMailbox, &query), RK_ERR_SUCCESS, "empty mailbox query");
    Check_((RK_BOOL)((query.objID == RK_MAILBOX_KOBJ_ID) &&
                     (query.objPtr == &publicMailbox) &&
                     (query.data.mailbox.full == RK_FALSE) &&
                     (query.data.mailbox.nItems == 0UL) &&
                     (query.data.mailbox.mesgWords == 2UL) &&
                     (query.data.mailbox.owner == NULL)), "empty mailbox snapshot");
    Expect_(kMailboxPeek(&publicMailbox, dataBuf), RK_ERR_BUFFER_EMPTY, "empty peek");
    Expect_(kMailboxRecv(&publicMailbox, dataBuf, RK_NO_WAIT), RK_ERR_BUFFER_EMPTY,
            "empty receive");
    Expect_(kMailboxSend(&publicMailbox, publicFirstBuf, RK_NO_WAIT), RK_ERR_SUCCESS,
            "deposit first");
    Expect_(kQuery(&publicMailbox, &query), RK_ERR_SUCCESS, "generic mailbox query");
    Check_((RK_BOOL)((query.data.mailbox.full == RK_TRUE) &&
                     (query.data.mailbox.nItems == 0UL)), "slot and application count");
    Expect_(kMailboxPeek(&publicMailbox, dataBuf), RK_ERR_SUCCESS, "peek occupied");
    ExpectPublic_(dataBuf, publicFirstBuf);
    Expect_(kMailboxSend(&publicMailbox, publicSecondBuf, RK_NO_WAIT), RK_ERR_BUFFER_FULL,
            "peek did not consume");
    Expect_(kMailboxDeinit(&publicMailbox), RK_ERR_TASK_INVALID_ST, "occupied destroy");
    Expect_(kMailboxOverwrite(&publicMailbox, publicSecondBuf), RK_ERR_SUCCESS, "overwrite");
    Expect_(kMailboxRecv(&publicMailbox, dataBuf, RK_NO_WAIT), RK_ERR_SUCCESS, "pick up latest");
    ExpectPublic_(dataBuf, publicSecondBuf);
    Expect_(kMailboxPeek(&publicMailbox, dataBuf), RK_ERR_BUFFER_EMPTY, "consumed latest");

    publicReceiveGo = 1U;
    Expect_(kMailboxRecv(&publicMailbox, dataBuf, RK_WAIT_FOREVER), RK_ERR_SUCCESS,
            "blocked receive");
    ExpectPublic_(dataBuf, publicFirstBuf);
    Expect_(kMailboxPeek(&publicMailbox, dataBuf), RK_ERR_BUFFER_EMPTY, "direct delivery");

    Expect_(kMailboxSend(&publicMailbox, publicFirstBuf, RK_NO_WAIT), RK_ERR_SUCCESS,
            "seed public full");
    publicSendGo = 1U;
    Expect_(kMailboxSend(&publicMailbox, publicSecondBuf, RK_WAIT_FOREVER), RK_ERR_SUCCESS,
            "blocked sender admitted");
    Expect_(kMailboxRecv(&publicMailbox, dataBuf, RK_NO_WAIT), RK_ERR_SUCCESS,
            "pick up admitted sender");
    ExpectPublic_(dataBuf, publicSecondBuf);

    Expect_(kMailboxRecv(&publicMailbox, dataBuf, WAIT_TICKS), RK_ERR_TIMEOUT,
            "empty receive timeout");
    Expect_(kMailboxSend(&publicMailbox, publicFirstBuf, RK_NO_WAIT), RK_ERR_SUCCESS,
            "seed public timeout");
    Expect_(kMailboxSend(&publicMailbox, publicSecondBuf, WAIT_TICKS), RK_ERR_TIMEOUT,
            "full send timeout");
    Expect_(kMailboxRecv(&publicMailbox, dataBuf, RK_NO_WAIT), RK_ERR_SUCCESS,
            "timed out send left original message");
    ExpectPublic_(dataBuf, publicFirstBuf);

    publicTimeoutGo = 1U;
    WaitQueued_(mHandle, &publicMailbox.waitingReceivers);
    Expect_(kMailboxQuery(&publicMailbox, &query), RK_ERR_SUCCESS, "queued receiver query");
    Check_((RK_BOOL)((query.data.mailbox.waitingReceivers == 1UL) &&
                     (query.data.mailbox.waitingSenders == 0UL)), "waiting receiver count");
    RK_TICK const timeoutDeadline = K_TICK_ADD(kTickGet(), SETUP_TICKS);
    while (mHandle->status != RK_READY)
        Check_((RK_BOOL)(!K_TICK_EXPIRED(timeoutDeadline)), "wait for receiver timeout");
    Check_((RK_BOOL)((mHandle->waitingMailboxPtr == NULL) && mHandle->timeOut),
           "timeout completes mailbox dependency");
    Expect_(kMailboxDeinit(&publicMailbox), RK_ERR_SUCCESS, "destroy after receiver timeout");
    Expect_(kMailboxInit(&publicMailbox, publicBuf, 2UL, NULL), RK_ERR_SUCCESS,
            "reinitialise before timed out receiver resumes");
    WaitFlag_(&publicTimeoutDone);
    Expect_(kMailboxDeinit(&publicMailbox), RK_ERR_SUCCESS, "destroy public mailbox");

#if (RK_CONF_ERR_CHECK == ON)
    Expect_(kMailboxRecv(&ownedMailbox, &word, RK_NO_WAIT), RK_ERR_NOT_OWNER,
            "only owner consumes");
#endif
    Expect_(kMailboxPeek(&ownedMailbox, &word), RK_ERR_SUCCESS, "public peek owned");
    Expect_(kMailboxQuery(&ownedMailbox, &query), RK_ERR_SUCCESS, "owned mailbox query");
    Check_((RK_BOOL)(query.data.mailbox.owner == aHandle), "mailbox owner snapshot");
    Check_((RK_BOOL)(word == initialMesg), "owned peek payload");

    chainGo = 1U;
    WaitFlag_(&chainActive);
    WaitQueued_(mHandle, &ownedMailbox.waitingSenders);
    Expect_(kMailboxQuery(&ownedMailbox, &query), RK_ERR_SUCCESS, "queued sender query");
    Check_((RK_BOOL)((query.data.mailbox.waitingSenders == 1UL) &&
                     (query.data.mailbox.full == RK_TRUE)), "waiting sender count");
    ExpectChain_(M_PRIO, "medium donor through active channel");
    Expect_(kMailboxSend(&ownedMailbox, &highMesg, WAIT_TICKS), RK_ERR_TIMEOUT,
            "high sender timeout");
    ExpectChain_(M_PRIO, "timeout leaves medium donor");
    Expect_(kMailboxOverwrite(&ownedMailbox, &replacementMesg), RK_ERR_SUCCESS,
            "overwrite full owned mailbox");
    Check_((RK_BOOL)(mHandle->waitingQueuePtr == &ownedMailbox.waitingSenders),
           "overwrite keeps blocked sender");
    highTimedOut = 1U;
    WaitFlag_(&highRetry);
    Expect_(kMailboxSend(&ownedMailbox, &highMesg, RK_WAIT_FOREVER), RK_ERR_SUCCESS,
            "high sender admitted first");
    Check_((RK_BOOL)((RK_TASK_PRIO(aHandle) == M_PRIO) &&
                     (RK_TASK_PRIO(bHandle) == B_PRIO)), "admission withdraws high donation");
    highDone = 1U;
    WaitFlag_(&mediumDone);
    Expect_(kTaskTerminate(&mHandle), RK_ERR_SUCCESS, "terminate released sender");

    WaitFlag_(&mailboxChainActive);
    Expect_(kMailboxSend(&ownedMailbox, &highMesg, WAIT_TICKS), RK_ERR_TIMEOUT,
            "timeout through second mailbox");
    Check_((RK_BOOL)((RK_TASK_PRIO(aHandle) == A_PRIO) &&
                     (RK_TASK_PRIO(bHandle) == A_PRIO)), "mailbox chain donation withdrawn");
    mailboxChainTimedOut = 1U;
    WaitFlag_(&ownerDone);
    WaitFlag_(&downstreamDone);
    Expect_(kTaskTerminate(&aHandle), RK_ERR_SUCCESS, "terminate unbound owner");
    printf("MB PASS mailbox delivery and transitive priority inheritance\r\n");
    Stop_();
}

VOID MTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG dataBuf[2] = {0UL};
#if (RK_CONF_DYNAMIC_OBJECTS == ON) && (RK_CONF_DYNAMIC_MAILBOXES_MAX > 0U)
    WaitFlag_(&dynamicReceiveGo);
    WaitQueued_(hHandle, &dynamicMailbox->waitingReceivers);
    Expect_(kMailboxDestroy(&dynamicMailbox), RK_ERR_TASK_INVALID_ST, "dynamic receiver queued");
    kSchLock();
    Expect_(kMailboxSend(dynamicMailbox, &initialMesg, RK_NO_WAIT), RK_ERR_SUCCESS,
            "deliver dynamic mailbox");
    Expect_(kMailboxDestroy(&dynamicMailbox), RK_ERR_SUCCESS, "free before receiver resumes");
    kSchUnlock();
#endif
    WaitFlag_(&publicReceiveGo);
    WaitQueued_(hHandle, &publicMailbox.waitingReceivers);
    Expect_(kMailboxDeinit(&publicMailbox), RK_ERR_TASK_INVALID_ST, "receiver still queued");
    kSchLock();
    RK_CR_AREA
    RK_CR_ENTER
    RK_gQemuTestForceIsr = 1U;
#if (RK_CONF_ERR_CHECK == ON) && defined(RK_QEMU_UNIT_TEST)
    Expect_(kMailboxSend(&publicMailbox, publicFirstBuf, RK_WAIT_FOREVER),
            RK_ERR_INVALID_ISR_PRIMITIVE, "ISR blocking send rejected");
#endif
    Expect_(kMailboxOverwrite(&publicMailbox, publicFirstBuf), RK_ERR_SUCCESS,
            "ISR direct delivery");
    RK_gQemuTestForceIsr = 0U;
    RK_CR_EXIT
    Check_((RK_BOOL)((hHandle->status == RK_READY) &&
                     (hHandle->waitingMailboxPtr == NULL)), "delivery completes mailbox dependency");
    Expect_(kMailboxDeinit(&publicMailbox), RK_ERR_SUCCESS, "destroy after direct delivery");
    Expect_(kMailboxInit(&publicMailbox, publicBuf, 2UL, NULL), RK_ERR_SUCCESS,
            "reinitialise before receiver resumes");
    kSchUnlock();

    WaitFlag_(&publicSendGo);
    WaitQueued_(hHandle, &publicMailbox.waitingSenders);
    Check_((RK_BOOL)(RK_RUNNING_PRIO == M_PRIO), "ownerless mailbox has no donation");
    RK_CR_ENTER
    RK_gQemuTestForceIsr = 1U;
    Expect_(kMailboxRecv(&publicMailbox, dataBuf, RK_NO_WAIT), RK_ERR_SUCCESS,
            "ISR consumes ownerless mailbox");
    RK_gQemuTestForceIsr = 0U;
    ExpectPublic_(dataBuf, publicFirstBuf);
    Expect_(kMailboxPeek(&publicMailbox, dataBuf), RK_ERR_SUCCESS, "slot refilled before wake");
    ExpectPublic_(dataBuf, publicSecondBuf);
    RK_CR_EXIT

    WaitFlag_(&publicTimeoutGo);
    Expect_(kMailboxRecv(&publicMailbox, dataBuf, WAIT_TICKS), RK_ERR_TIMEOUT,
            "timed out receiver resumes after reinitialisation");
    publicTimeoutDone = 1U;

    WaitFlag_(&chainActive);
    Expect_(kMailboxSend(&ownedMailbox, &mediumMesg, RK_WAIT_FOREVER), RK_ERR_SUCCESS,
            "medium sender admitted second");
    Check_((RK_BOOL)(RK_TASK_PRIO(aHandle) == A_PRIO), "last donation withdrawn");
    mediumDone = 1U;
    Stop_();
}

VOID ATask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG received = 0UL;
    ULONG replyBytes = 0UL;
    RK_CHANNEL_ATTR attr = {&request, sizeof(request), &received, sizeof(received), &replyBytes};
    WaitFlag_(&chainGo);
#if (RK_CONF_ERR_CHECK == ON)
    Expect_(kMailboxSend(&ownedMailbox, &initialMesg, RK_WAIT_FOREVER),
            RK_ERR_TASK_INVALID_ST, "owner cannot block sending to itself");
#endif
    Expect_(kChannelCall(&channel, &attr, RK_WAIT_FOREVER), RK_ERR_SUCCESS, "A call B");
    Check_((RK_BOOL)((received == reply) && (replyBytes == sizeof(reply))), "B reply");
    Check_((RK_BOOL)(RK_RUNNING_PRIO == H_PRIO), "A still inherits high sender");
    Expect_(kMailboxRecv(&ownedMailbox, &received, RK_NO_WAIT), RK_ERR_SUCCESS,
            "consume overwritten slot");
    Check_((RK_BOOL)(received == replacementMesg), "overwrite kept latest pending value");
    WaitFlag_(&highDone);
    RK_CR_AREA
    RK_CR_ENTER
    Expect_(kMailboxRecv(&ownedMailbox, &received, RK_NO_WAIT), RK_ERR_SUCCESS,
            "consume high sender");
    Check_((RK_BOOL)((mHandle->status == RK_READY) &&
                     (mHandle->waitingMailboxPtr == NULL)), "sender dependency completed");
    RK_CR_EXIT
    Check_((RK_BOOL)(received == highMesg), "priority ordered senders");
    WaitFlag_(&mediumDone);
    Expect_(kMailboxRecv(&ownedMailbox, &received, RK_NO_WAIT), RK_ERR_SUCCESS,
            "consume medium sender");
    Check_((RK_BOOL)(received == mediumMesg), "medium sender payload");

    WaitFlag_(&bReplyDone);
    Expect_(kMailboxSend(&ownedMailbox, &initialMesg, RK_NO_WAIT), RK_ERR_SUCCESS,
            "seed owner for second chain");
    Expect_(kMailboxSend(&downstreamMailbox, &request, RK_WAIT_FOREVER),
            RK_ERR_SUCCESS, "A blocked on B mailbox");
    Expect_(kMailboxRecv(&ownedMailbox, &received, RK_NO_WAIT), RK_ERR_SUCCESS,
            "consume after second chain timeout");
    Check_((RK_BOOL)(received == initialMesg), "timed out sender never admitted");
    Check_((RK_BOOL)(RK_RUNNING_PRIO == A_PRIO), "A restored after second chain");
    Expect_(kMailboxDeinit(&ownedMailbox), RK_ERR_SUCCESS, "destroy owned mailbox");
    Check_((RK_BOOL)((aHandle->ownedMailboxList.size == 0UL) &&
                     (RK_RUNNING_PRIO == A_PRIO)), "owner unbound and restored");
    ownerDone = 1U;
    Stop_();
}

VOID BTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG received = 0UL;
    RK_CHANNEL_CALL_DATA call = {0};
    Expect_(kChannelAccept(&channel, &call, &received, sizeof(received), NULL,
                           RK_WAIT_FOREVER), RK_ERR_SUCCESS, "B accepts A");
    Check_((RK_BOOL)(received == request), "A request");
    ExpectChain_(A_PRIO, "active invocation baseline");
    chainActive = 1U;
    WaitQueued_(hHandle, &ownedMailbox.waitingSenders);
    ExpectChain_(H_PRIO, "high donation reaches active B");
    WaitFlag_(&highTimedOut);
    ExpectChain_(M_PRIO, "high timeout restores medium donation");
    highRetry = 1U;
    WaitQueued_(hHandle, &ownedMailbox.waitingSenders);
    ExpectChain_(H_PRIO, "high retry donation reaches active B");
    Expect_(kChannelReply(&call, &reply, sizeof(reply)), RK_ERR_SUCCESS, "B replies A");
    Check_((RK_BOOL)(RK_RUNNING_PRIO == B_PRIO), "B restored after reply");
    bReplyDone = 1U;

    WaitQueued_(aHandle, &downstreamMailbox.waitingSenders);
    Check_((RK_BOOL)(RK_RUNNING_PRIO == A_PRIO), "B inherits A mailbox sender");
    mailboxChainActive = 1U;
    WaitQueued_(hHandle, &ownedMailbox.waitingSenders);
    Check_((RK_BOOL)((RK_TASK_PRIO(aHandle) == H_PRIO) &&
                     (RK_RUNNING_PRIO == H_PRIO)), "H raises A and downstream mailbox owner");
    WaitFlag_(&mailboxChainTimedOut);
    Check_((RK_BOOL)(RK_RUNNING_PRIO == A_PRIO), "B restored A mailbox donation");
    Expect_(kMailboxRecv(&downstreamMailbox, &received, RK_NO_WAIT), RK_ERR_SUCCESS,
            "admit A mailbox sender");
    Check_((RK_BOOL)((received == initialMesg) &&
                     (RK_RUNNING_PRIO == B_PRIO)), "B restored after mailbox handoff");
    Expect_(kMailboxRecv(&downstreamMailbox, &received, RK_NO_WAIT), RK_ERR_SUCCESS,
            "consume A mailbox message");
    Check_((RK_BOOL)(received == request), "A mailbox payload");
    Expect_(kMailboxDeinit(&downstreamMailbox), RK_ERR_SUCCESS, "destroy downstream mailbox");
    downstreamDone = 1U;
    Stop_();
}
