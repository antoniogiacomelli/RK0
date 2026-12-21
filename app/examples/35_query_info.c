/* SPDX-License-Identifier: Apache-2.0 */
/* Reuse one query result across the kernel's named object types. */
#include <kapi.h>
#include <stdio.h>

#define STACKSIZE 256U

RK_DECLARE_TASK(queryHandle, QueryTask, queryStack, STACKSIZE)
static RK_MEM_PARTITION partition;
static ULONG blockBuf[2] K_ALIGN(RK_WORD_SIZE);
#if (RK_CONF_SEMAPHORE == ON)
static RK_SEMAPHORE semaphore;
#endif
#if (RK_CONF_MUTEX == ON)
static RK_MUTEX mutex;
#endif
#if (RK_CONF_SLEEP_QUEUE == ON)
static RK_SLEEP_QUEUE sleepQueue;
#endif
#if (RK_CONF_BARRIER == ON)
static RK_BARRIER barrier;
#endif
#if (RK_CONF_MAILBOX == ON)
RK_DECLARE_MAILBOX(mailbox, mailboxBuf, 1U)
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
RK_DECLARE_BROADCAST_MESG(broadcast, broadcastBuf, ULONG)
#endif
#if (RK_CONF_SYNCH_MESG == ON)
static RK_CHANNEL channel;
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
static RK_MESG_ENDPOINT endpoint;
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
static RK_TIMER timer;
static VOID Callout_(VOID *argsPtr)
{
    (void)argsPtr;
}
#endif
#if (RK_CONF_MRM == ON)
static RK_MRM mrm;
static RK_MRM_BUF mrmBufs[2];
static ULONG mrmDataBuf[2] K_ALIGN(RK_WORD_SIZE);
#endif

static VOID Check_(RK_BOOL const ok, CHAR const *const wherePtr)
{
    if (ok == RK_FALSE)
    {
        printf("QI FAIL %s\r\n", wherePtr);
        while (1) { }
    }
}

static VOID Require_(RK_ERR const err, CHAR const *const wherePtr)
{
    Check_((RK_BOOL)(err == RK_ERR_SUCCESS), wherePtr);
}

static VOID Query_(VOID const *const objPtr, RK_OBJ_ID const id,
                   RK_QUERY_INFO *const infoPtr)
{
    Require_(kQuery(objPtr, infoPtr), "generic query");
    Check_((RK_BOOL)((infoPtr->objID == id) && (infoPtr->objPtr == objPtr)),
           "query identity");
}

int main(void)
{
    kCoreInit();
    kInit();
    while (1) { }
}

VOID kApplicationInit(VOID)
{
    Require_(kTaskInit(&queryHandle, QueryTask, RK_NO_ARGS, "query",
                       queryStack, STACKSIZE, 2U, RK_PREEMPT), "query task");
}

VOID QueryTask(VOID *argsPtr)
{
    (void)argsPtr;
    RK_QUERY_INFO query;

    Require_(kMemPartitionInit(&partition, blockBuf, sizeof(blockBuf[0]), 2UL),
             "partition init");
    Query_(&partition, RK_MEMALLOC_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.memPartition.nMaxBlocks == 2UL) &&
                     (query.data.memPartition.nFreeBlocks == 2UL) &&
                     (query.data.memPartition.blkSize == sizeof(blockBuf[0]))),
           "partition snapshot");
    VOID *const blockPtr = kMemPartitionAlloc(&partition);
    Check_((RK_BOOL)(blockPtr != NULL), "allocate");
    Require_(kMemPartitionQuery(&partition, &query), "typed partition query");
    Check_((RK_BOOL)(query.data.memPartition.nFreeBlocks == 1UL), "free blocks");
    Require_(kMemPartitionFree(&partition, blockPtr), "free");

#if (RK_CONF_SEMAPHORE == ON)
    Require_(kSemaphoreInit(&semaphore, 2U, 3U, RK_WAIT_FIFO), "semaphore init");
    Query_(&semaphore, RK_SEMAPHORE_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.semaphore.value == 2U) &&
                     (query.data.semaphore.maxValue == 3U) &&
                     (query.data.semaphore.waitOrder == RK_WAIT_FIFO) &&
                     (query.data.semaphore.waitingTasks == 0UL)), "semaphore");
#endif
#if (RK_CONF_MUTEX == ON)
    Require_(kMutexInit(&mutex, RK_PRIO_INHERITANCE, RK_NO_CEILING), "mutex init");
    Require_(kMutexLock(&mutex, RK_WAIT_FOREVER), "mutex lock");
    Query_(&mutex, RK_MUTEX_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.mutex.lock == RK_TRUE) &&
                     (query.data.mutex.ownerPtr == queryHandle) &&
                     (query.data.mutex.protocol == RK_PRIO_INHERITANCE)), "mutex");
    Require_(kMutexUnlock(&mutex), "mutex unlock");
#endif
#if (RK_CONF_SLEEP_QUEUE == ON)
    Require_(kSleepQueueInit(&sleepQueue, RK_WAIT_FIFO), "sleep queue init");
    Check_((RK_BOOL)(kSleepQueueSignal(&sleepQueue) == RK_ERR_EMPTY_WAITING_QUEUE),
           "lost signal");
    Query_(&sleepQueue, RK_SLEEPQ_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.sleepQueue.waitingTasks == 0UL) &&
                     (query.data.sleepQueue.lostSignals == 1UL) &&
                     (query.data.sleepQueue.waitOrder == RK_WAIT_FIFO)), "sleep queue");
#endif
#if (RK_CONF_BARRIER == ON)
    Require_(kBarrierInit(&barrier, 2U), "barrier init");
    Query_(&barrier, RK_BARRIER_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.barrier.parties == 2U) &&
                     (query.data.barrier.arrived == 0U)), "barrier");
#endif
#if (RK_CONF_MAILBOX == ON)
    Require_(kMailboxInit(&mailbox, mailboxBuf, 1UL, queryHandle), "mailbox init");
    mailbox.nItems = 7UL;
    ULONG const value = 11UL;
    Require_(kMailboxSend(&mailbox, &value, RK_NO_WAIT), "mailbox send");
    Query_(&mailbox, RK_MAILBOX_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.mailbox.full == RK_TRUE) &&
                     (query.data.mailbox.nItems == 7UL) &&
                     (query.data.mailbox.owner == queryHandle)), "mailbox");
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
    Require_(kBroadcastMesgInit(&broadcast, broadcastBuf, 1UL), "broadcast init");
    Query_(&broadcast, RK_BROADCAST_MESG_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.broadcastMesg.mesgWords == 1UL) &&
                     (query.data.broadcastMesg.waitingReceivers == 0UL) &&
                     (query.data.broadcastMesg.activeReceivers == 0UL)), "broadcast");
#endif
#if (RK_CONF_SYNCH_MESG == ON)
    Require_(kChannelInit(&channel, &queryHandle, SYNCH_INVOCATION), "channel init");
    Query_(&channel, RK_CHANNEL_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.channel.receiver == queryHandle) &&
                     (query.data.channel.state == RK_CHANNEL_IDLE) &&
                     (query.data.channel.mode == SYNCH_INVOCATION)), "channel");
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
    Require_(kMesgEndpointInit(&endpoint, queryHandle, RK_MESG_SEND_ONLY), "endpoint init");
    Query_(&endpoint, RK_MESG_ENDPOINT_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.mesgEndpoint.task == queryHandle) &&
                     (query.data.mesgEndpoint.mode == RK_MESG_SEND_ONLY) &&
                     (query.data.mesgEndpoint.queuedMessages == 0UL)), "endpoint");
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
    Require_(kTimerInit(&timer, 0UL, RK_MS_TO_TICKS(1000UL), Callout_, NULL,
                       RK_TIMER_ONESHOT), "timer init");
    Query_(&timer, RK_TIMER_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.timer.active == RK_TRUE) &&
                     (query.data.timer.period == RK_MS_TO_TICKS(1000UL)) &&
                     (query.data.timer.funPtr == Callout_)), "timer");
    Require_(kTimerCancel(&timer), "timer cancel");
    Query_(&timer, RK_TIMER_KOBJ_ID, &query);
    Check_((RK_BOOL)(query.data.timer.active == RK_FALSE), "inactive timer");
#endif
#if (RK_CONF_MRM == ON)
    Require_(kMRMInit(&mrm, mrmBufs, mrmDataBuf, 2UL, 1UL), "MRM init");
    Query_(&mrm, RK_MRM_KOBJ_ID, &query);
    Check_((RK_BOOL)((query.data.mrm.publisherHandle == queryHandle) &&
                     (query.data.mrm.nFreeBuffers == 2UL) &&
                     (query.data.mrm.currBufPtr == NULL)), "MRM");
#endif
    Require_(kEventSet(queryHandle, RK_EVENT_1), "set event");
    Require_(kEventQuery(NULL, &query), "event query");
    Check_((RK_BOOL)((query.objID == RK_TASKHANDLE_KOBJ_ID) &&
                     (query.objPtr == queryHandle) &&
                     (query.data.task.flagsCurr == RK_EVENT_1)), "task snapshot");

    RK_OBJ_ID invalidID = RK_INVALID_KOBJ;
    Check_((RK_BOOL)(kQuery(&invalidID, &query) == RK_ERR_INVALID_OBJ),
           "unsupported object tag");
#if (RK_CONF_ERR_CHECK == ON)
    Check_((RK_BOOL)(kQuery(NULL, &query) == RK_ERR_OBJ_NULL), "null object");
    Check_((RK_BOOL)(kQuery(&partition, NULL) == RK_ERR_OBJ_NULL), "null output");
#if (RK_CONF_MAILBOX == ON)
    Check_((RK_BOOL)(kMailboxQuery((RK_MAILBOX *)&partition, &query) ==
                     RK_ERR_INVALID_OBJ), "typed query rejects different object");
#endif
#endif
    printf("QI PASS common query snapshots\r\n");
    while (1)
        kSleep(RK_MS_TO_TICKS(1000UL));
}
