/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/*                                                                            */
/* RK0 - The Embedded Real-Time Kernel '0'                                     */
/* VERSION: V0.95.0                                                           */
/*  (C) 2026 Antonio Giacomelli                           */
/*                                                                            */
/******************************************************************************/

/*
 * Regression bench:
 * Extended rendezvous follows the accepted caller's effective priority until
 * reply, retaining the service priority until the caller receives it.
 *
 * S prio 3 accepts A prio 5. S must run at A's priority, even though S's
 * nominal priority is higher. H prio 2 gets RK_ERR_CHANNEL_BUSY while A is
 * active and cannot change S's priority. After A completes, H can queue on
 * the same channel and raise S while it waits. When S replies, the reply must
 * be copied and the timeout disarmed before scheduler decisions can delay A.
 * H inspects the committed reply before A resumes in kChannelCall.
 * Finally, H calls A while A is waiting for S to reply. H's donation must
 * reach S through the active invocation and be withdrawn when H times out.
 */

#include <kapi.h>
#include <stdio.h>

#define STACKSIZE 192U

#define S_PRIO 3U
#define H_PRIO 2U
#define A_PRIO 5U

#define POLL_TICKS 1U
#define ACTIVE_START_DELAY_TICKS RK_MS_TO_TICKS(20)
#define HIGH_QUEUE_OBSERVE_TICKS RK_MS_TO_TICKS(60)
#define ACTIVE_CALL_TIMEOUT_TICKS RK_MS_TO_TICKS(160)
#define POST_REPLY_BUSY_TICKS RK_MS_TO_TICKS(220)
#define ABANDON_CALL_TIMEOUT_TICKS RK_MS_TO_TICKS(120)
#define ABANDON_OBSERVE_TICKS RK_MS_TO_TICKS(180)
#define CHECK_PENDING_REPLY RK_EVENT_1

RK_DECLARE_TASK(sHandle, STask, sStack, STACKSIZE)
RK_DECLARE_TASK(hHandle, HTask, hStack, STACKSIZE)
RK_DECLARE_TASK(aHandle, ATask, aStack, STACKSIZE)

static RK_CHANNEL channel;
static RK_CHANNEL aChannel;

static volatile UINT highCallerGo;
static volatile UINT highCallerBusy;
static volatile UINT highCallerRetry;
static volatile UINT activeReplyObserved;
static volatile UINT highReplyObserved;
static volatile UINT abandonCallerGo;
static volatile UINT abandonCallerTimedOut;
static volatile UINT nestedCallerGo;
static volatile UINT nestedAccepted;
static volatile UINT nestedHighTimedOut;
static volatile UINT nestedHighRetry;
static volatile UINT nestedReplyObserved;
static volatile UINT serverDone;

static ULONG activeReq = 0xA5A50005UL;
static ULONG activeReply = 0x5A5A0005UL;
static ULONG highReq = 0xA5A50002UL;
static ULONG highReply = 0x5A5A0002UL;
static ULONG abandonReq = 0xA5A5DEADUL;

static VOID TestFaultStop_(VOID)
{
    while (1)
    {
        kErrHandler(RK_FAULT_APP_CRASH);
    }
}

static VOID TestPassStop_(VOID)
{
    while (1)
    {
        kSleep(RK_MS_TO_TICKS(1000));
    }
}

static VOID TestFail_(CHAR const *const wherePtr)
{
    printf("XR FAIL %s t=%lu\r\n", wherePtr, kTickGetMs());
    K_ASSERT(0);
    TestFaultStop_();
}

static VOID TestCheckErr_(RK_ERR const err, CHAR const *const wherePtr)
{
    if (err != RK_ERR_SUCCESS)
    {
        printf("XR ERR %s err=%d\r\n", wherePtr, err);
        K_ASSERT(err == RK_ERR_SUCCESS);
        TestFaultStop_();
    }
}

static VOID WaitForFlag_(volatile UINT const *const flagPtr)
{
    while (*flagPtr == 0U)
    {
        kSleep(POLL_TICKS);
    }
}

static VOID BusyWaitTicks_(RK_TICK const ticks)
{
    RK_TICK const deadline = K_TICK_ADD(kTickGet(), ticks);

    while (!K_TICK_EXPIRED(deadline))
    {
        RK_COMPILER_BARRIER
    }
}

static VOID ExpectReplyCopied_(RK_CHANNEL_CALL_DATA const *const callPtr,
                               ULONG const expected,
                               RK_BOOL const boundedCall,
                               CHAR const *const wherePtr)
{
    ULONG const *const replyPtr = (ULONG const *)callPtr->replyPtr;

    if ((replyPtr == NULL) || (*replyPtr != expected))
    {
        printf("XR REPLY %s exp=0x%lx got=0x%lx\r\n", wherePtr, expected,
               (replyPtr == NULL) ? 0UL : *replyPtr);
        TestFail_(wherePtr);
    }

    if ((boundedCall == RK_TRUE) &&
        (kTimeoutNodeIsArmed(&callPtr->caller->timeoutNode) == RK_TRUE))
    {
        TestFail_("reply left caller timeout armed");
    }
}

static VOID ExpectServerPrio_(RK_PRIO const expected,
                              CHAR const *const wherePtr)
{
    RK_PRIO const actual = RK_TASK_PRIO(sHandle);

    if (actual != expected)
    {
        printf("XR PRIO %s exp=%u got=%u\r\n", wherePtr, (UINT)expected,
               (UINT)actual);
        TestFail_(wherePtr);
    }
}

static VOID ExpectQueuedCaller_(RK_TASK_HANDLE const expected,
                                CHAR const *const wherePtr)
{
    if ((channel.state != RK_CHANNEL_QUEUED) ||
        (channel.sender != expected) || (channel.receiver != sHandle))
    {
        TestFail_(wherePtr);
    }
}

static VOID ExpectNestedPrio_(RK_PRIO const expected,
                              CHAR const *const wherePtr)
{
    if ((channel.state != RK_CHANNEL_ACTIVE) || (channel.sender != aHandle) ||
        (RK_TASK_PRIO(aHandle) != expected))
    {
        TestFail_(wherePtr);
    }
    ExpectServerPrio_(expected, wherePtr);
}

int main(void)
{
    kCoreInit();
    kInit();

    TestFaultStop_();
}

VOID kApplicationInit(VOID)
{
    TestCheckErr_(kTaskInit(&sHandle, STask, RK_NO_ARGS, "S", sStack,
                            STACKSIZE, S_PRIO, RK_PREEMPT),
                  "task S");
    TestCheckErr_(kTaskInit(&hHandle, HTask, RK_NO_ARGS, "H", hStack,
                            STACKSIZE, H_PRIO, RK_PREEMPT),
                  "task H");
    TestCheckErr_(kTaskInit(&aHandle, ATask, RK_NO_ARGS, "A", aStack,
                            STACKSIZE, A_PRIO, RK_PREEMPT),
                  "task A");
    TestCheckErr_(kChannelInit(&channel, &sHandle,
                               SYNCH_INVOCATION), "server channel");
    TestCheckErr_(kChannelInit(&aChannel, &aHandle,
                               SYNCH_INVOCATION), "A server channel");

    printf("XR bench: extended rendezvous reply delivery\r\n");
}

VOID HTask(VOID *args)
{
    ULONG reply = 0UL;
    ULONG replyBytes = 0UL;
    RK_CHANNEL_ATTR attr = {&highReq, sizeof(highReq), &reply,
                          sizeof(reply), &replyBytes};
    RK_UNUSEARGS

    WaitForFlag_(&highCallerGo);

    if (kChannelCall(&channel, &attr, RK_WAIT_FOREVER) != RK_ERR_CHANNEL_BUSY)
    {
        TestFail_("H occupied channel was not busy");
    }
    highCallerBusy = 1U;
    TestCheckErr_(kEventGet(CHECK_PENDING_REPLY, RK_EVENT_ANY, NULL,
                            RK_WAIT_FOREVER), "H wait for reply handoff");
    if ((channel.state != RK_CHANNEL_REPLIED) || (channel.sender != aHandle) ||
        (sHandle->status != RK_SENDING) || (aHandle->status != RK_READY) ||
        (kTimeoutNodeIsArmed(&aHandle->timeoutNode) == RK_TRUE))
    {
        TestFail_("reply pending caller receipt");
    }
    kTaskUpdateEffectivePrio(sHandle);
    ExpectServerPrio_(A_PRIO, "S retains A priority until receipt");
    WaitForFlag_(&highCallerRetry);

    TestCheckErr_(kChannelCall(&channel, &attr, RK_WAIT_FOREVER),
                  "H call S");

    if ((reply != highReply) || (replyBytes != sizeof(highReply)))
    {
        TestFail_("H reply mismatch");
    }

    highReplyObserved = 1U;
    WaitForFlag_(&nestedAccepted);

    if (kChannelCall(&aChannel, &attr, ABANDON_CALL_TIMEOUT_TICKS) != RK_ERR_TIMEOUT)
    {
        TestFail_("H nested call timeout");
    }
    ExpectNestedPrio_(A_PRIO, "H timeout withdraws nested donation");
    nestedHighTimedOut = 1U;
    WaitForFlag_(&nestedHighRetry);

    TestCheckErr_(kChannelCall(&aChannel, &attr, RK_WAIT_FOREVER),
                  "H call A again");
    if ((reply != highReply) || (replyBytes != sizeof(highReply)))
    {
        TestFail_("H nested reply mismatch");
    }
    nestedReplyObserved = 1U;
    WaitForFlag_(&serverDone);
    TestPassStop_();
}

VOID ATask(VOID *args)
{
    ULONG reply = 0UL;
    ULONG replyBytes = 0UL;
    RK_CHANNEL_ATTR attr = {&activeReq, sizeof(activeReq), &reply,
                          sizeof(reply), &replyBytes};
    RK_UNUSEARGS

    kSleep(ACTIVE_START_DELAY_TICKS);

    TestCheckErr_(kChannelCall(&channel, &attr, ACTIVE_CALL_TIMEOUT_TICKS),
                  "A call S");

    if ((reply != activeReply) || (replyBytes != sizeof(activeReply)))
    {
        TestFail_("A reply mismatch");
    }

    activeReplyObserved = 1U;
    WaitForFlag_(&abandonCallerGo);

    reply = 0UL;
    replyBytes = 0UL;
    attr.reqPtr = &abandonReq;
    attr.reqBytes = sizeof(abandonReq);
    attr.replyPtr = &reply;
    attr.replyMaxBytes = sizeof(reply);
    attr.replyBytesPtr = &replyBytes;

    RK_ERR const err =
        kChannelCall(&channel, &attr, ABANDON_CALL_TIMEOUT_TICKS);
    if (err != RK_ERR_TIMEOUT)
    {
        printf("XR ABANDON timeout exp=%d got=%d\r\n", RK_ERR_TIMEOUT, err);
        TestFail_("A abandoned timeout");
    }

    abandonCallerTimedOut = 1U;
    WaitForFlag_(&nestedCallerGo);

    attr.reqPtr = &activeReq;
    attr.reqBytes = sizeof(activeReq);
    TestCheckErr_(kChannelCall(&channel, &attr, RK_WAIT_FOREVER),
                  "A nested call S");
    if ((reply != activeReply) || (replyBytes != sizeof(activeReply)))
    {
        TestFail_("A nested reply mismatch");
    }
    RK_CHANNEL_CALL_DATA call = {0};
    ULONG recv = 0UL;
    TestCheckErr_(kChannelAccept(&aChannel, &call, &recv, sizeof(recv),
                                  NULL, RK_NO_WAIT), "A accept H");
    if ((call.caller != hHandle) || (recv != highReq) ||
        (RK_RUNNING_PRIO != H_PRIO))
    {
        TestFail_("A accepted nested H");
    }
    TestCheckErr_(kChannelReply(&call, &highReply, sizeof(highReply)),
                  "A reply H");
    if (RK_RUNNING_PRIO != A_PRIO)
    {
        TestFail_("A restores nominal priority");
    }
    WaitForFlag_(&serverDone);
    TestPassStop_();
}

VOID STask(VOID *args)
{
    ULONG recv = 0UL;
    ULONG reqBytes = 0UL;
    RK_CHANNEL_CALL_DATA call = {0};
    RK_UNUSEARGS

    TestCheckErr_(kChannelAccept(&channel, &call, &recv, sizeof(recv),
                                  &reqBytes, RK_WAIT_FOREVER),
                  "S accept A");

    if ((recv != activeReq) || (reqBytes != sizeof(activeReq)) ||
        (call.caller != aHandle))
    {
        TestFail_("S accepted wrong active caller");
    }

    ExpectServerPrio_(A_PRIO, "S adopted A");
    printf("XR: S accepted A, prio exp=%u got=%u\r\n", (UINT)A_PRIO,
           (UINT)RK_RUNNING_PRIO);

    highCallerGo = 1U;
    kSleep(HIGH_QUEUE_OBSERVE_TICKS);

    if ((highCallerBusy == 0U) || (channel.state != RK_CHANNEL_ACTIVE) ||
        (channel.sender != aHandle))
    {
        TestFail_("H changed active transaction");
    }
    ExpectServerPrio_(A_PRIO, "busy H leaves accepted priority unchanged");
    printf("XR: busy H left active server priority, prio exp=%u got=%u\r\n",
           (UINT)A_PRIO, (UINT)RK_RUNNING_PRIO);

    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR const maskedReply = kChannelReply(&call, &activeReply,
                                             sizeof(activeReply));
    RK_CR_EXIT
    if ((maskedReply != RK_ERR_TASK_INVALID_ST) ||
        (channel.state != RK_CHANNEL_ACTIVE) ||
        (kTimeoutNodeIsArmed(&aHandle->timeoutNode) == RK_FALSE))
    {
        TestFail_("reply with interrupts masked changed active call");
    }

    /* H must run between reply commit and A's receipt. */
    kSchLock();
    TestCheckErr_(kEventSet(hHandle, CHECK_PENDING_REPLY), "S schedule H observer");
    TestCheckErr_(kChannelReply(&call, &activeReply, sizeof(activeReply)),
                  "S reply A");
    kSchUnlock();

    ExpectReplyCopied_(&call, activeReply, RK_TRUE, "A reply copied");
    if ((channel.state != RK_CHANNEL_IDLE) || (channel.sender != NULL) ||
        (aHandle->waitingChannelPtr != NULL))
    {
        TestFail_("S returned before A received reply");
    }
    ExpectServerPrio_(S_PRIO, "S restored after A receipt");
    printf("XR: S restored after A reply, prio exp=%u got=%u\r\n",
           (UINT)S_PRIO, (UINT)RK_RUNNING_PRIO);
    BusyWaitTicks_(POST_REPLY_BUSY_TICKS);

    /* Let A verify its payload after the server's higher-priority work. */
    WaitForFlag_(&activeReplyObserved);
    highCallerRetry = 1U;
    kSleep(HIGH_QUEUE_OBSERVE_TICKS);
    ExpectQueuedCaller_(hHandle, "H queued after A completed");
    ExpectServerPrio_(H_PRIO, "queued H raises server");

    TestCheckErr_(kChannelAccept(&channel, &call, &recv, sizeof(recv),
                                  &reqBytes, RK_NO_WAIT),
                  "S accept H");

    if ((recv != highReq) || (reqBytes != sizeof(highReq)) ||
        (call.caller != hHandle))
    {
        TestFail_("S accepted wrong high caller");
    }

    ExpectServerPrio_(H_PRIO, "S adopted H");
    printf("XR: S accepted H, prio exp=%u got=%u\r\n", (UINT)H_PRIO,
           (UINT)RK_RUNNING_PRIO);
    TestCheckErr_(kChannelReply(&call, &highReply, sizeof(highReply)),
                  "S reply H");

    ExpectReplyCopied_(&call, highReply, RK_FALSE, "H reply copied");
    ExpectServerPrio_(S_PRIO, "S restored after H reply");
    printf("XR: S restored after H reply, prio exp=%u got=%u\r\n",
           (UINT)S_PRIO, (UINT)RK_RUNNING_PRIO);

    abandonCallerGo = 1U;
    TestCheckErr_(kChannelAccept(&channel, &call, &recv, sizeof(recv),
                                  &reqBytes, RK_WAIT_FOREVER),
                  "S accept abandoned A");

    if ((recv != abandonReq) || (reqBytes != sizeof(abandonReq)) ||
        (call.caller != aHandle))
    {
        TestFail_("S accepted wrong abandoned caller");
    }

    ExpectServerPrio_(A_PRIO, "S adopted abandoned A");
    printf("XR: S accepted abandoned A, prio exp=%u got=%u\r\n",
           (UINT)A_PRIO, (UINT)RK_RUNNING_PRIO);
    kSleep(ABANDON_OBSERVE_TICKS);

    if ((abandonCallerTimedOut == 0U) ||
        (channel.state != RK_CHANNEL_ABANDONED))
    {
        TestFail_("A did not abandon active call");
    }
    ExpectServerPrio_(S_PRIO, "S restored after A timeout");
    printf("XR: S restored after A timeout, prio exp=%u got=%u\r\n",
           (UINT)S_PRIO, (UINT)RK_RUNNING_PRIO);

    TestCheckErr_(kChannelReply(&call, NULL, 0UL), "S closes abandoned A");
    ExpectServerPrio_(S_PRIO, "S restored after abandoned reply");
    printf("XR: S restored after abandoned reply, prio exp=%u got=%u\r\n",
           (UINT)S_PRIO, (UINT)RK_RUNNING_PRIO);

    nestedCallerGo = 1U;
    TestCheckErr_(kChannelAccept(&channel, &call, &recv, sizeof(recv),
                                  &reqBytes, RK_WAIT_FOREVER), "S accept nested A");
    ExpectNestedPrio_(A_PRIO, "S adopted nested A");
    nestedAccepted = 1U;
    while (aChannel.state != RK_CHANNEL_QUEUED)
    {
        kSleep(POLL_TICKS);
    }
    ExpectNestedPrio_(H_PRIO, "H raises A and active S");
    WaitForFlag_(&nestedHighTimedOut);
    ExpectNestedPrio_(A_PRIO, "S restored A priority after H timeout");

    nestedHighRetry = 1U;
    while (aChannel.state != RK_CHANNEL_QUEUED)
    {
        kSleep(POLL_TICKS);
    }
    ExpectNestedPrio_(H_PRIO, "H retry raises A and active S");
    TestCheckErr_(kChannelReply(&call, &activeReply, sizeof(activeReply)),
                  "S reply to nested A");
    ExpectServerPrio_(S_PRIO, "S restored after nested reply");
    WaitForFlag_(&nestedReplyObserved);
    if (RK_TASK_PRIO(aHandle) != A_PRIO)
    {
        TestFail_("A restored after nested reply");
    }

    serverDone = 1U;
    WaitForFlag_(&activeReplyObserved);
    WaitForFlag_(&highReplyObserved);
    printf("XR PASS extended rendezvous priority adoption\r\n");
    TestPassStop_();
}
