/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V0.95.0  | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* COMPONENT: HIGH-LEVEL SCHEDULER                                            */
/******************************************************************************/

#define RK_SOURCE_CODE

#include <ksch.h>
#include <kcoredefs.h>
#include <kmem.h>
#include <ksystasks.h>
#include <ktaskevents.h>
#include <ktimer.h>
#include <ktrace.h>
#include <kmesg.h>

/* scheduler info shared across the system */
RK_TCBQ RK_gReadyQueue[RK_RDYQSIZ]; /* Table of ready queues */
RK_TCB *RK_gRunPtr; /* running TCB pointer */
RK_TCB RK_gTcbs[RK_NTHREADS]; /* table of TCBs */
#if (RK_CONF_POSTPROC == ON)
RK_TASK_HANDLE RK_gPostProcTaskHandle; /* system task for post-processing */
#endif
RK_TASK_HANDLE RK_gIdleTaskHandle; /* system idle task handle */
volatile struct RK_STRUCT_RUNTIME RK_gRunTime; /* global runtime information */
volatile ULONG RK_gReadyBitmask; /* current ready bitmask */
volatile ULONG RK_gReadyPos; /* extracted position from ready bitmask */
volatile UINT RK_gPendingCtxtSwtch = 0; /* Requests deferred by the scheduler lock. */
volatile UINT RK_gSchLock = 0;  /* scheduler locking global; note how it's handled locally for each task on the kSchLock/Unlock functions*/

/* scheduler local shared info  */
static RK_PRIO highestPrio = 0;
static RK_PRIO const lowestPrio = RK_CONF_MIN_PRIO;
static RK_PRIO const idleTaskPrio = RK_CONF_MIN_PRIO + 1;
static RK_PRIO const readyBitmaskPrioLimit = sizeof(ULONG) * 8U; /* 32 */
static RK_TID pPid = 0; /* number of active tasks */
static RK_BOOL RK_gTaskPoolInit = RK_FALSE;
static RK_BOOL RK_gSystemTasksInit = RK_FALSE;
static RK_MEM_PARTITION RK_gTaskPool;
static RK_MEM_PARTITION *RK_gTaskDynStackPartByPid[RK_NTHREADS];
static RK_TASK_HANDLE RK_gTaskHandleByPid[RK_NTHREADS];

#define kPendCtxSwtchNow_()\
do{ RK_gPendingCtxtSwtch = 0U;\
    RK_DSB\
    RK_PEND_CTXTSWTCH\
    RK_ISB\
}while(0)

#define kDeferCtxSwtch_()\
do { RK_gPendingCtxtSwtch = 1U;\
    RK_COMPILER_BARRIER\
} while(0)

/* fwded decls */
static inline RK_PRIO kCalcNextTaskPrio_(VOID);
static inline RK_BOOL kReadyTaskPreemptsRunning_(VOID);
static inline UINT kTickDispatchDecision_(RK_BOOL const tickMadeTaskReady);

/* compile-time assertions trick (C99) */
#ifndef RK_DISABLE_STATIC_ASSERTS
typedef char RK_TCB_SP_OFFSET_ASSERT[(offsetof(RK_TCB, sp) == 0U) ? 1 : -1];
typedef char
    RK_TCB_STATUS_OFFSET_ASSERT[(offsetof(RK_TCB, status) == 4U) ? 1 : -1];
typedef char
    RK_TCB_RUNCNT_OFFSET_ASSERT[(offsetof(RK_TCB, runCnt) == 8U) ? 1 : -1];
typedef char
    RK_TCB_SAVEDLR_OFFSET_ASSERT[(offsetof(RK_TCB, savedLR) == 12U) ? 1 : -1];
typedef char
    RK_TCB_STACKADDR_OFFSET_ASSERT[(offsetof(RK_TCB, stackBufPtr) == 16U) ? 1
                                                                          : -1];
typedef char
ASSERT_ADDR_SIZEOF_ULONG[(sizeof(RK_ADDR) == sizeof(UINTPTR)) ? 1 : -1];

#endif


/******************************************************************************/
/* SCHEDULER LOCK                                                             */
/******************************************************************************/
/* shall be called while irqs are disabled */
VOID kPendCtxSwtch(VOID)
{
    if ((RK_gRunPtr != NULL) && (RK_gRunPtr->status == RK_READY) &&
        (RK_gSchLock > 0U))
    {
        kDeferCtxSwtch_();
    }
    else if ((RK_gRunPtr != NULL) && (RK_gRunPtr->status != RK_RUNNING))
    {
        kPendCtxSwtchNow_();
    }
    else if (RK_gSchLock == 0U)
    {
        kPendCtxSwtchNow_();
    }
    else
    {
        kDeferCtxSwtch_();
    }
}

VOID kSchLock(VOID)
{
    if (RK_gRunPtr->preempt == 0UL)
    {
        return;
    }
    RK_CR_AREA
    RK_CR_ENTER
    RK_gSchLock++;
    RK_gRunPtr->schLock = RK_gSchLock;
    RK_DSB
    RK_ISB
    RK_CR_EXIT
}

VOID kSchUnlock(VOID)
{
    if (RK_gSchLock == 0UL)
    {
        return;
    }
    RK_CR_AREA
    RK_CR_ENTER
    RK_gSchLock--;
    RK_gRunPtr->schLock = RK_gSchLock;
    if ((RK_gSchLock == 0U) && (RK_gPendingCtxtSwtch != 0U))
    {
        kPendCtxSwtchNow_();
    }
    RK_CR_EXIT
}

/******************************************************************************/
/* TASK QUEUE MANAGEMENT                                                      */
/******************************************************************************/
/* Check whether the ready bitmap can represent the priority. */
static inline RK_BOOL kReadyBitmaskTracksPrio_(RK_PRIO prio)
{
    return ((RK_BOOL)(prio < readyBitmaskPrioLimit));
}

/* Mark a representable priority as having ready tasks. */
static inline VOID kReadyBitmaskSet_(RK_PRIO prio)
{
    if (kReadyBitmaskTracksPrio_(prio) == RK_TRUE)
    {
        RK_gReadyBitmask |= 1UL << prio;
    }
}

/* Clear the ready bit for a priority whose queue has become empty. */
static inline VOID kReadyBitmaskClear_(RK_PRIO prio)
{
    if (kReadyBitmaskTracksPrio_(prio) == RK_TRUE)
    {
        RK_gReadyBitmask &= ~(1UL << prio);
    }
}

RK_ERR kTCBQInit(RK_TCBQ *const kobj)
{

    RK_ERR err = kListInit(kobj);

    return (err);
}

RK_ERR kTCBQEnq(RK_TCBQ *const kobj, RK_TCB *const tcbPtr)
{

    RK_ERR err = kListAddTail(kobj, &(tcbPtr->tcbNode));
    if (kobj == &RK_gReadyQueue[tcbPtr->priority])
    {
        kReadyBitmaskSet_(tcbPtr->priority);
    }

    return (err);
}

RK_ERR kTCBQJam(RK_TCBQ *const kobj, RK_TCB *const tcbPtr)
{

    RK_ERR err = kListAddHead(kobj, &(tcbPtr->tcbNode));
    if (kobj == &RK_gReadyQueue[tcbPtr->priority])
    {
        kReadyBitmaskSet_(tcbPtr->priority);
        RK_DMB
    }
    return (err);
}

RK_ERR kTCBQDeq(RK_TCBQ *const kobj, RK_TCB **const tcbPPtr)
{
    RK_NODE *dequeuedNodePtr = NULL;
    RK_ERR err = kListRemoveHead(kobj, &dequeuedNodePtr);
    *tcbPPtr = K_GET_TCB_ADDR(dequeuedNodePtr);
    K_ASSERT(*tcbPPtr != NULL);
    RK_TCB const *tcbPtr_ = *tcbPPtr;
    RK_PRIO prio_ = tcbPtr_->priority;
    if ((kobj == &RK_gReadyQueue[prio_]) && (kobj->size == 0))
    {
        kReadyBitmaskClear_(prio_);
        RK_DMB
    }
    return (err);
}

RK_ERR kTCBQRem(RK_TCBQ *const kobj, RK_TCB **const tcbPPtr)
{
    RK_NODE *dequeuedNodePtr = &((*tcbPPtr)->tcbNode);
    kListRemove(kobj, dequeuedNodePtr);
    *tcbPPtr = K_GET_TCB_ADDR(dequeuedNodePtr);
    RK_TCB const *tcbPtr_ = *tcbPPtr;
    RK_PRIO prio_ = tcbPtr_->priority;
    if ((kobj == &RK_gReadyQueue[prio_]) && (kobj->size == 0))
    {
        kReadyBitmaskClear_(prio_);
        RK_DMB
    }
    return (RK_ERR_SUCCESS);
}

RK_TCB *kTCBQPeek(RK_TCBQ *const kobj)
{
    RK_NODE *nodePtr = kobj->listDummy.nextPtr;
    RK_TCB *retPtr = (K_GET_CONTAINER_ADDR(nodePtr, RK_TCB, tcbNode));
    return (retPtr);
}

RK_ERR kTCBQEnqByPrio(RK_TCBQ *const kobj, RK_TCB *const tcbPtr)
{
    RK_NODE *currNodePtr = &(kobj->listDummy);

    while (currNodePtr->nextPtr != &(kobj->listDummy))
    {
        RK_TCB const *currTcbPtr = K_GET_TCB_ADDR(currNodePtr->nextPtr);
        if (currTcbPtr->priority > tcbPtr->priority)
        {
            break;
        }
        currNodePtr = currNodePtr->nextPtr;
    }

    RK_ERR err = kListInsertAfter(kobj, currNodePtr, &(tcbPtr->tcbNode));

    return (err);
}

/* enqueue a task in a kobj's wait queue based on its priority */
RK_ERR kWaitQEnqByPrio(RK_TCBQ *const kobj, RK_TCB *const tcbPtr)
{
    K_ASSERT(kobj != NULL);
    K_ASSERT(tcbPtr != NULL);
    K_ASSERT(tcbPtr->waitingQueuePtr == NULL);

    RK_ERR const err = kTCBQEnqByPrio(kobj, tcbPtr);
    if (err == RK_ERR_SUCCESS)
    {
        tcbPtr->waitingQueuePtr = kobj;
        tcbPtr->waitingQueueOrder = RK_WAIT_PRIORITY;
    }

    return (err);
}
/* enqueue a task in a kobj's wait queue at the tail */
RK_ERR kWaitQEnqTail(RK_TCBQ *const kobj, RK_TCB *const tcbPtr)
{
    K_ASSERT(kobj != NULL);
    K_ASSERT(tcbPtr != NULL);
    K_ASSERT(tcbPtr->waitingQueuePtr == NULL);

    RK_ERR const err = kTCBQEnq(kobj, tcbPtr);
    if (err == RK_ERR_SUCCESS)
    {
        tcbPtr->waitingQueuePtr = kobj;
        tcbPtr->waitingQueueOrder = RK_WAIT_FIFO;
    }

    return (err);
}
/* enqueue a task in a kobj's wait queue  given its policy */
RK_ERR kWaitQEnq(RK_TCBQ *const kobj, RK_TCB *const tcbPtr,
                 RK_OPTION const waitOrder)
{
    K_ASSERT((waitOrder == RK_WAIT_FIFO) || (waitOrder == RK_WAIT_PRIORITY));
    return ((waitOrder == RK_WAIT_FIFO) ? kWaitQEnqTail(kobj, tcbPtr)
                                       : kWaitQEnqByPrio(kobj, tcbPtr));
}

/* remove a task from a kobj's wait queue */
RK_ERR kWaitQRemove(RK_TCBQ *const kobj, RK_TCB *const tcbPtr)
{
    K_ASSERT(kobj != NULL);
    K_ASSERT(tcbPtr != NULL);
    K_ASSERT(tcbPtr->waitingQueuePtr == kobj);

    RK_TCB *remPtr = tcbPtr;
    RK_ERR const err = kTCBQRem(kobj, &remPtr);
    if (err == RK_ERR_SUCCESS)
    {
        remPtr->waitingQueuePtr = NULL;
    }

    return (err);
}
/* Return the first live waiter in queue order. A logically expired task
 * may still be linked until deferred processing claims its timeout.
 * Skipping such tasks prevents a late resource grant and excludes their
 * donations when calculating an owner's inherited priority. */
RK_TCB *kWaitQPeek(RK_TCBQ const *const kobj)
{
    RK_NODE const *node = kobj->listDummy.nextPtr;
    while (node != &kobj->listDummy)
    {
        RK_TCB *const taskPtr = K_GET_TCB_ADDR(node);
        if (kTimeoutNodeExpired(&taskPtr->timeoutNode) == RK_FALSE)
        {
            return (taskPtr);
        }
        node = node->nextPtr;
    }
    return (NULL);
}

/* dequeue the first waiter that can still receive a grant */
RK_ERR kWaitQDeq(RK_TCBQ *const kobj, RK_TCB **const tcbPPtr)
{
    K_ASSERT(kobj != NULL);
    K_ASSERT(tcbPPtr != NULL);

    *tcbPPtr = kWaitQPeek(kobj);
    if (*tcbPPtr == NULL)
    {
        return (RK_ERR_LIST_EMPTY);
    }
    return (kWaitQRemove(kobj, *tcbPPtr));
}

/* reeschedule a task based on current running priority, preemptibility and
scheduler lock state */
RK_ERR kReschedTask(RK_TCB *tcbPtr)
{

    if ((RK_gRunPtr->priority > tcbPtr->priority) && RK_gRunPtr->preempt == 1UL)
    {
        if (RK_gSchLock == 0UL)
        {
            kPendCtxSwtchNow_();
            return (RK_ERR_SUCCESS); /* RUNNING prio is lower*/
        }
        else
        {
            kDeferCtxSwtch_();
            return (RK_ERR_RESCHED_PENDING); /* RUNNING prio is lower but
                                                scheduler is locked */
        }
    }
    return (RK_ERR_RESCHED_NOT_NEEDED); /* RUNNING prio is higher */
}

/* reeval dispatch after the RUNNING task priority changes in place. */
RK_ERR kReschedRunning(VOID)
{
    RK_PRIO const readyPrio = kCalcNextTaskPrio_();

    if ((RK_gRunPtr != NULL) && (RK_gRunPtr->status == RK_RUNNING) &&
        (RK_gRunPtr->preempt == 1UL) && (readyPrio < RK_gRunPtr->priority))
    {
        kPendCtxSwtch();
        if (RK_gSchLock != 0UL)
        {
            return (RK_ERR_RESCHED_PENDING);
        }
        return (RK_ERR_SUCCESS);
    }
    return (RK_ERR_RESCHED_NOT_NEEDED);
}

/* Choose the more urgent priority using RK0's lower-number-first ordering. */
static inline RK_PRIO kTaskMinPrio_(RK_PRIO const currentPrio,
                                    RK_PRIO const candidatePrio)
{
    return ((candidatePrio < currentPrio) ? candidatePrio : currentPrio);
}

#if (RK_CONF_MUTEX == ON)
/*  kWaitQPeek() selects
 the next eligible donor, allowing the owner to retain the strongest
  priority required by its remaining waiters and owned mutexes. */
static RK_PRIO kTaskOwnedMutexPrio_(RK_TCB *const ownerTcb,
                                    RK_PRIO const currentPrio)
{
    RK_PRIO newPrio = currentPrio;
    RK_NODE *nodePtr = ownerTcb->ownedMutexList.listDummy.nextPtr;

    while (nodePtr != &ownerTcb->ownedMutexList.listDummy)
    {
        RK_MUTEX *mtxPtr = K_GET_CONTAINER_ADDR(nodePtr, RK_MUTEX, mutexNode);

        if (mtxPtr->protocol == RK_PRIO_CEILING)
        {
            newPrio = kTaskMinPrio_(newPrio,
                                    mtxPtr->mutexPrioCeiling);
        }
        else if ((mtxPtr->protocol == RK_PRIO_INHERITANCE) &&
                 (mtxPtr->waitingQueue.size > 0UL))
        {
            RK_TCB *waiterPtr = kWaitQPeek(&mtxPtr->waitingQueue);
            if (waiterPtr != NULL)
            {
                newPrio = kTaskMinPrio_(newPrio, waiterPtr->priority);
            }
        }

        nodePtr = nodePtr->nextPtr;
        RK_COMPILER_BARRIER
    }

    return (newPrio);
}
#endif

#if (RK_CONF_MAILBOX == ON)
/* Owned mailboxes inherit from their most urgent eligible senders. */
static RK_PRIO kTaskOwnedMailboxPrio_(RK_TCB const *const taskPtr,
                                      RK_PRIO const currentPrio)
{
    RK_PRIO newPrio = currentPrio;
    RK_NODE const *nodePtr = taskPtr->ownedMailboxList.listDummy.nextPtr;
    while (nodePtr != &taskPtr->ownedMailboxList.listDummy)
    {
        RK_MAILBOX const *const mboxPtr = K_GET_CONTAINER_ADDR(nodePtr, RK_MAILBOX, ownerNode);
        RK_TCB const *const senderPtr = kWaitQPeek(&mboxPtr->waitingSenders);
        if (senderPtr != NULL)
        {
            newPrio = kTaskMinPrio_(newPrio, senderPtr->priority);
        }
        nodePtr = nodePtr->nextPtr;
        RK_COMPILER_BARRIER
    }
    return (newPrio);
}
#endif

#if (RK_CONF_SYNCH_MESG == ON)
/* An active invocation uses its caller's effective priority as the server's
 * base. A committed reply retains the final priority until receipt. */
static RK_PRIO kTaskChannelBasePrio_(RK_TCB const *const taskPtr,
                                     RK_PRIO const currentPrio)
{
    RK_NODE const *nodePtr = taskPtr->channelList.listDummy.nextPtr;
    while (nodePtr != &taskPtr->channelList.listDummy)
    {
        RK_CHANNEL const *const channelPtr =
            K_GET_CONTAINER_ADDR(nodePtr, RK_CHANNEL_BINDING, node)->channelPtr;
        if ((channelPtr->receiver == taskPtr) && (channelPtr->mode == SYNCH_INVOCATION))
        {
            if ((channelPtr->state == RK_CHANNEL_ACTIVE) &&
                (kTimeoutNodeExpired(&channelPtr->sender->timeoutNode) == RK_FALSE))
                return (channelPtr->sender->priority);
            if (channelPtr->state == RK_CHANNEL_REPLIED)
                return (channelPtr->data.invocation.acceptedPriority);
        }
        nodePtr = nodePtr->nextPtr;
        RK_COMPILER_BARRIER
    }
    return (currentPrio);
}

/* Queued sends and calls contribute their live sender's effective priority. */
static RK_PRIO kTaskChannelWaiterPrio_(RK_TCB const *const taskPtr,
                                       RK_PRIO const currentPrio)
{
    RK_PRIO newPrio = currentPrio;
    RK_NODE const *nodePtr = taskPtr->channelList.listDummy.nextPtr;
    while (nodePtr != &taskPtr->channelList.listDummy)
    {
        RK_CHANNEL const *const channelPtr =
            K_GET_CONTAINER_ADDR(nodePtr, RK_CHANNEL_BINDING, node)->channelPtr;
        if ((channelPtr->receiver == taskPtr) && (channelPtr->state == RK_CHANNEL_QUEUED) &&
            (kTimeoutNodeExpired(&channelPtr->sender->timeoutNode) == RK_FALSE))
        {
            newPrio = kTaskMinPrio_(newPrio, channelPtr->sender->priority);
        }
        nodePtr = nodePtr->nextPtr;
        RK_COMPILER_BARRIER
    }
    return (newPrio);
}
#endif

#if (RK_CONF_BARRIER == ON)
/* ceiling of the task's current barrier participation */
static RK_PRIO kTaskBarrierCeilingPrio_(RK_TCB *const taskPtr,
                                        RK_PRIO const currentPrio)
{
    RK_BARRIER const *const barrierPtr = taskPtr->barrierCeilingPtr;

    if ((barrierPtr != NULL) &&
        (barrierPtr->objID == RK_BARRIER_KOBJ_ID) &&
        (barrierPtr->barrierPrioCeilingEnabled == RK_TRUE))
    {
        return (kTaskMinPrio_(currentPrio,
                              barrierPtr->barrierPrioCeiling));
    }

    return (currentPrio);
}
#endif

#if (RK_CONF_BROADCAST_MESG == ON)
/*  the ceiling of the broadcast cohort (fancy word)
the task has joined whe enabled. */
static RK_PRIO kTaskBroadcastCeilingPrio_(RK_TCB *const taskPtr,
                                     RK_PRIO const currentPrio)
{
    RK_BROADCAST_MESG const *const mboxPtr = taskPtr->broadcastCeilingPtr;

    if ((mboxPtr != NULL) &&
        (mboxPtr->objID == RK_BROADCAST_MESG_KOBJ_ID) &&
        (mboxPtr->prioCeilingEnabled == RK_TRUE))
    {
        return (kTaskMinPrio_(currentPrio,
                              mboxPtr->prioCeiling));
    }

    return (currentPrio);
}
#endif

#if (RK_CONF_ASYNCH_MESG == ON)
/*  ceiling of a valid message pool when enabled. */
static RK_PRIO kTaskAsynchMesgPoolCeilingPrio_(
    RK_MEM_PARTITION const *const poolPtr,
    RK_PRIO const currentPrio)
{
    if ((poolPtr != NULL) &&
        (poolPtr->objID == RK_MEMALLOC_KOBJ_ID) &&
        (poolPtr->mesgPrioCeilingEnabled == RK_TRUE))
    {
        return (kTaskMinPrio_(currentPrio, poolPtr->mesgPrioCeiling));
    }

    return (currentPrio);
}

/*
  apply the asynchronous-message priority ceiling. Each owned message points
  back to its pool, and each pool may contribute one ceiling. A task waiting to
  allocate from a ceiling-enabled pool is also raised while it remains queued
  on that pool */
static RK_PRIO kTaskAsynchMesgCeilingPrio_(RK_TCB *const taskPtr,
                                           RK_PRIO const currentPrio)
{
    if (taskPtr->mesgEndpointPtr == NULL)
    {
        return (currentPrio);
    }

    RK_PRIO newPrio = currentPrio;
    RK_NODE *nodePtr = taskPtr->mesgEndpointPtr->ownedMesgList.listDummy.nextPtr;

    while (nodePtr != &taskPtr->mesgEndpointPtr->ownedMesgList.listDummy)
    {
        RK_MESG const *const mesgPtr =
            K_GET_CONTAINER_ADDR(nodePtr, RK_MESG, ownerNode);
        RK_MEM_PARTITION const *const poolPtr = mesgPtr->poolPtr;

        newPrio = kTaskAsynchMesgPoolCeilingPrio_(poolPtr, newPrio);

        nodePtr = nodePtr->nextPtr;
        RK_COMPILER_BARRIER
    }

    if ((taskPtr->mesgEndpointPtr->allocDestPtr != NULL) &&
        (taskPtr->waitingQueuePtr != NULL))
    {
        RK_MEM_PARTITION const *const poolPtr =
            K_GET_CONTAINER_ADDR(taskPtr->waitingQueuePtr,
                                 RK_MEM_PARTITION, waitingQueue);
        newPrio = kTaskAsynchMesgPoolCeilingPrio_(poolPtr, newPrio);
    }

    return (newPrio);
}
#endif

/*
 * !!!!!!!!
 * Effective priority is the highest scheduling priority required by every
 * active protocol affecting this task.
 * E.g.: 1) asynch ceiling raises Task A
 *       2) Task A is blocked on mutex owned by Task B
 *       3) Task B may inherit Task A's raised priority
 * This helper only calculates the value; kTaskUpdateEffectivePrio() applies it
 * and requeues/reschedules the task when it changes.
 */
static RK_PRIO kTaskCalcEffectivePrio_(RK_TCB *const taskPtr)
{
    RK_PRIO newPrio = taskPtr->prioNominal;

#if (RK_CONF_SYNCH_MESG == ON)
    /*
     * During an active extended rendezvous, the server adopts the caller's
     * priority as its scheduling base. This can raise or lower the server.
     */
    newPrio = kTaskChannelBasePrio_(taskPtr, newPrio);
#endif

#if (RK_CONF_BARRIER == ON)
    /*
     * Barrier ceilings protect a whole cyclic phase, not just the blocked
     * wait point; otherwise lower-priority participants could be delayed before
     * reaching the barrier.
     */
    newPrio = kTaskBarrierCeilingPrio_(taskPtr, newPrio);
#endif

#if (RK_CONF_BROADCAST_MESG == ON)
    /*
     * BroadcastMesg ceilings protect tasks that explicitly joined the
     * broadcast cohort, plus receivers while they are parked in broadcast recv.
     */
    newPrio = kTaskBroadcastCeilingPrio_(taskPtr, newPrio);
#endif

#if (RK_CONF_MUTEX == ON)
    /* Owned mutexes contribute PIP donors or immediate priority ceilings. */
    newPrio = kTaskOwnedMutexPrio_(taskPtr, newPrio);
#endif

#if (RK_CONF_SYNCH_MESG == ON)
    /*
     * Plain-rendezvous receivers inherit from queued direct senders. Servers
     * inherit from queued invocation callers while they remain queued.
     */
    newPrio = kTaskChannelWaiterPrio_(taskPtr, newPrio);
#endif

#if (RK_CONF_MAILBOX == ON)
    newPrio = kTaskOwnedMailboxPrio_(taskPtr, newPrio);
#endif

#if (RK_CONF_ASYNCH_MESG == ON)
    /*
     * Message ceilings come from owned messages and from pending allocation on
     * a ceiling-enabled pool.
     */
    newPrio = kTaskAsynchMesgCeilingPrio_(taskPtr, newPrio);
#endif

    return (newPrio);
}

/* Apply an effective priority change, reorder the affected queue when
 * required, and reconsider dispatch. The caller holds the critical section. */
static RK_BOOL kTaskApplyEffectivePrio_(RK_TCB *const tcbPtr,
                                        RK_PRIO const newPrio,
                                        RK_TCB *const actorPtr)
{
    if (tcbPtr->priority == newPrio)
    {
        return (RK_FALSE);
    }

    RK_PRIO const oldPrio = tcbPtr->priority;
    RK_TCBQ *const waitQueuePtr = tcbPtr->waitingQueuePtr;

    if (tcbPtr->status == RK_READY)
    {
        RK_TCB *remPtr = tcbPtr;
        RK_ERR err = kTCBQRem(&RK_gReadyQueue[oldPrio], &remPtr);
        K_ASSERT(err == RK_ERR_SUCCESS);

        tcbPtr->priority = newPrio;
        kTraceRecordTaskPrioFrom(tcbPtr, oldPrio, newPrio, actorPtr);

        err = kTCBQEnq(&RK_gReadyQueue[tcbPtr->priority], tcbPtr);
        K_ASSERT(err == RK_ERR_SUCCESS);

        if (RK_gRunPtr != NULL)
        {
            kReschedTask(tcbPtr);
        }
    }
    else if ((waitQueuePtr != NULL) &&
             (tcbPtr->waitingQueueOrder == RK_WAIT_PRIORITY))
    {
        RK_ERR err = kWaitQRemove(waitQueuePtr, tcbPtr);
        K_ASSERT(err == RK_ERR_SUCCESS);

        tcbPtr->priority = newPrio;
        kTraceRecordTaskPrioFrom(tcbPtr, oldPrio, newPrio, actorPtr);

        err = kWaitQEnqByPrio(waitQueuePtr, tcbPtr);
        K_ASSERT(err == RK_ERR_SUCCESS);
    }
    else
    {
        /* FIFO waiters keep their position when their effective priority changes. */
        tcbPtr->priority = newPrio;
        kTraceRecordTaskPrioFrom(tcbPtr, oldPrio, newPrio, actorPtr);
        if ((tcbPtr->status == RK_RUNNING) && (RK_gRunPtr != NULL))
        {
            kReschedRunning();
        }
    }

    return (RK_TRUE);
}

RK_BOOL kTaskRaiseEffectivePrio(RK_TCB *const tcbPtr,
                                RK_PRIO const priority)
{
    if ((tcbPtr == NULL) || (tcbPtr->init != RK_TRUE))
    {
        return (RK_FALSE);
    }

    RK_CR_AREA
    RK_CR_ENTER

    RK_PRIO const newPrio = kTaskMinPrio_(tcbPtr->priority, priority);
    RK_BOOL const changed = kTaskApplyEffectivePrio_(tcbPtr, newPrio, RK_gRunPtr);

    RK_CR_EXIT
    return (changed);
}

/* Recompute and apply one task's effective priority atomically.
 * The caller holds the interrupt mask through the queue update. */
static RK_BOOL kTaskUpdateEffectivePrioLocked_(RK_TCB *const tcbPtr,
                                               RK_TCB *const actorPtr)
{
    if ((tcbPtr == NULL) || (tcbPtr->init != RK_TRUE))
    {
        return (RK_FALSE);
    }

    RK_PRIO const newPrio = kTaskCalcEffectivePrio_(tcbPtr);
    return (kTaskApplyEffectivePrio_(tcbPtr, newPrio, actorPtr));
}

RK_BOOL kTaskUpdateEffectivePrio(RK_TCB *const tcbPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_BOOL const changed = kTaskUpdateEffectivePrioLocked_(tcbPtr, RK_gRunPtr);
    RK_CR_EXIT
    return (changed);
}

VOID kTaskUpdateEffectivePrioChain(RK_TCB *const tcbPtr)
{
    kTaskUpdateEffectivePrioChainFrom(tcbPtr, RK_gRunPtr);
}

/* Return the receiver or resource owner that inherits this task's priority.
 * Return NULL when there is no recipient. Call with interrupts disabled. */
RK_TCB *kTaskPriorityRecipient(RK_TCB const *const taskPtr)
{
#if (RK_CONF_MAILBOX == ON)
    RK_MAILBOX const *const mboxPtr = taskPtr->waitingMailboxPtr;
    if ((mboxPtr != NULL) && (mboxPtr->owner != NULL) &&
        (taskPtr->waitingQueuePtr == &mboxPtr->waitingSenders))
    {
        return (mboxPtr->owner);
    }
#endif
#if (RK_CONF_SYNCH_MESG == ON)
    RK_CHANNEL const *const channelPtr = taskPtr->waitingChannelPtr;
    if ((channelPtr != NULL) && (channelPtr->sender == taskPtr) &&
        ((channelPtr->state == RK_CHANNEL_QUEUED) ||
         (channelPtr->state == RK_CHANNEL_ACTIVE)))
    {
        return (channelPtr->receiver);
    }
#endif
#if (RK_CONF_MUTEX == ON)
    RK_MUTEX const *const waitMtxPtr = taskPtr->waitingForMutexPtr;
    if ((taskPtr->status == RK_BLOCKED) && (taskPtr->waitingQueuePtr != NULL) &&
        (waitMtxPtr != NULL) && (waitMtxPtr->protocol == RK_PRIO_INHERITANCE))
    {
        return (waitMtxPtr->ownerPtr);
    }
#else
    K_UNUSE(taskPtr);
#endif
    return (NULL);
}

/* Propagate a priority change through the affected resource owners and
 * receivers. For each task, recalculate its effective priority,
 * update queue membership and identify the next recipient atomically.
 * An unchanged priority ends propagation. In deferred timeout processing,
 * restoring the interrupt state between owners allows SysTick and other
 * IRQs to run during a potentially long inheritance chain. */
VOID kTaskUpdateEffectivePrioChainFrom(RK_TCB *const tcbPtr,
                                       RK_TCB *const actorPtr)
{
    RK_TCB *currTcbPtr = tcbPtr;
    RK_CR_AREA
    while (currTcbPtr != NULL)
    {
        RK_CR_ENTER
        RK_BOOL const changed = kTaskUpdateEffectivePrioLocked_(currTcbPtr, actorPtr);
        currTcbPtr = (changed == RK_TRUE) ? kTaskPriorityRecipient(currTcbPtr) : NULL;
        /* Restore the caller's interrupt state before visiting the next owner. */
        RK_CR_EXIT
    }

    RK_ISB
}

static inline RK_ERR kQueueReadyTask_(RK_TCB *const tcbPtr)
{
#if (RK_CONF_POSTPROC == ON)
    if (tcbPtr->tid == RK_POSTPROC_TASK_ID)
    {
        return kTCBQJam(&RK_gReadyQueue[tcbPtr->priority], tcbPtr);
    }
#endif
    return kTCBQEnq(&RK_gReadyQueue[tcbPtr->priority], tcbPtr);
}

RK_ERR kReadySwtch(RK_TCB *const tcbPtr)
{
    RK_ERR const err = kQueueReadyTask_(tcbPtr);
    if (err == RK_ERR_SUCCESS)
    {
        tcbPtr->status = RK_READY;
        return (kReschedTask(tcbPtr));
    }
    return (err);
}
/* ready a task without testing if switch is needed */
RK_ERR kReadyNoSwtch(RK_TCB *const tcbPtr)
{
    K_ASSERT(tcbPtr != NULL);
    RK_ERR const err = kQueueReadyTask_(tcbPtr);
    K_ASSERT(err == RK_ERR_SUCCESS);

    tcbPtr->status = RK_READY;

    RK_DMB

    return (RK_ERR_SUCCESS);
}

/* fwded private helpers */
static inline VOID kPreemptRunningTask_(VOID);

/******************************************************************************/
/* YIELD/CTXT SWTCH RUNNING TASK                                              */
/******************************************************************************/
VOID kYield(VOID)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_PRIO const readyPrio = kCalcNextTaskPrio_();

    if (readyPrio <= RK_gRunPtr->priority)
    {
        /* Keep the running task off the ready queues until PendSV. */
        RK_gRunPtr->yield = RK_TRUE;
        RK_COMPILER_BARRIER
        kPendCtxSwtch();
    }
    RK_CR_EXIT
}

/******************************************************************************/
/* TASK CONTROL BLOCK MANAGEMENT                                              */
/******************************************************************************/
/* Copy the task name into the TCB and terminate it within the fixed-size
 * buffer. */
static inline VOID kWriteTaskName_(RK_TCB *const tcbPtr, CHAR * const  name)
{
    RK_MEMCPY(tcbPtr->taskName, name, RK_OBJ_MAX_NAME_LEN - 1);
    /* in case one does not account for the '/0' */
    tcbPtr->taskName[RK_OBJ_MAX_NAME_LEN-1] = '\0';

}

static inline RK_ERR kTaskPoolInit_(ULONG const nTcbs);

/* initialise the TCB pool on first use. */
static inline RK_ERR kTaskPoolEnsureInit_(ULONG const nTcbs)
{
    if (RK_gTaskPoolInit == RK_TRUE)
    {
        return (RK_ERR_SUCCESS);
    }
    return (kTaskPoolInit_(nTcbs));
}

/* Check the minimum stack size, even word count, and eight-byte alignment. */
static inline RK_BOOL kTaskStackGeometryValid_(RK_STACK const *const stackBufPtr, ULONG const stackSize)
{
    if (stackBufPtr == NULL)
    {
        return (RK_FALSE);
    }

    if ((stackSize < RK_MIN_STACKSIZE) || ((stackSize & 1UL) != 0UL))
    {
        return (RK_FALSE);
    }
    /* is its address  aligned to 8? */
    return ((((ULONG)stackBufPtr & 0x7UL) == 0UL) ? RK_TRUE : RK_FALSE);
}

/* initialise the TCB partition for the requested number of tasks, including
 * the system tasks. */
static RK_ERR kTaskPoolInit_(ULONG const nTcbs)
{
    RK_CR_AREA
    RK_CR_ENTER

    if (RK_gTaskPoolInit == RK_TRUE)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_DOUBLE_INIT);
    }

    if ((nTcbs < RK_N_SYSTASKS) || (nTcbs > RK_NTHREADS))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_PARAM);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    RK_ERR err =
        kMemPartitionInit(&RK_gTaskPool, RK_gTcbs, sizeof(RK_TCB), nTcbs);
    if (err == RK_ERR_SUCCESS)
    {
        kTraceNameObject(&RK_gTaskPool, "TCBPool");
        RK_gTaskPoolInit = RK_TRUE;
    }
    RK_CR_EXIT
    return (err);
}
/* Build the initial stack frame and initialise the task's control block and
 * resource lists. */
static RK_ERR kTaskInitTcb_(RK_TCB *const tcbPtr, RK_TID const tid,
                            RK_TASKENTRY const taskFunc, VOID *argsPtr,
                            RK_STACK *const stackBufPtr, ULONG const stackSize)
{
    if (kInitStack_(stackBufPtr, stackSize, taskFunc, argsPtr) !=
        RK_ERR_SUCCESS)
    {
        return (RK_ERR_ERROR);
    }

    RK_MEMSET(tcbPtr, 0, sizeof(RK_TCB));
    tcbPtr->stackBufPtr = stackBufPtr;
    tcbPtr->sp = &stackBufPtr[stackSize - R4_OFFSET];
    tcbPtr->stackSize = stackSize;
    tcbPtr->status = RK_TCB_INITIALISED;
    tcbPtr->tid = tid;
    tcbPtr->savedLR = 0xFFFFFFFDU;
    tcbPtr->lostSignals = 0UL;
#if (RK_CONF_SLEEP_RELEASE == ON)
    tcbPtr->wakeTime = 0UL;
#endif
#if ((RK_CONF_SLEEP_RELEASE == ON) || (RK_CONF_SLEEP_UNTIL == ON))
    tcbPtr->overrunCount = 0UL;
#endif
    tcbPtr->waitingQueuePtr = NULL;
    tcbPtr->init = RK_TRUE;

#if (RK_CONF_BROADCAST_MESG == ON)
    tcbPtr->broadcastCeilingPtr = NULL;
    tcbPtr->broadcastWaitingPtr = NULL;
    tcbPtr->broadcastMinReceivers = 0U;
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
    tcbPtr->mesgEndpointPtr = NULL;
#endif
#if (RK_CONF_SYNCH_MESG == ON)
    kListInit(&tcbPtr->channelList);
    tcbPtr->waitingChannelPtr = NULL;
#endif

#if (RK_CONF_MAILBOX == ON)
    kListInit(&tcbPtr->ownedMailboxList);
#endif

#if (RK_CONF_MUTEX == ON)
    kListInit(&tcbPtr->ownedMutexList);
    tcbPtr->waitingForMutexPtr = NULL;
#endif
#if (RK_CONF_BARRIER == ON)
    tcbPtr->barrierCeilingPtr = NULL;
#endif

    return (RK_ERR_SUCCESS);
}
/* Allocate and initialise a TCB, register its handle, and ready it
 * immediately when the scheduler is already running. */
static RK_ERR
kTaskCreateFromPool_(RK_TASK_HANDLE *taskHandlePtr, RK_TASKENTRY const taskFunc,
                     VOID *argsPtr, CHAR *const taskName,
                     RK_STACK *const stackBufPtr, ULONG const stackSize,
                     RK_PRIO const priority, RK_OPTION const preempt)
{
    RK_TCB *newTcbPtr = (RK_TCB *)kMemPartitionAlloc(&RK_gTaskPool);
    if (newTcbPtr == NULL)
    {
        return (RK_ERR_TASK_POOL_EMPTY);
    }

    RK_TID tid = (RK_TID)(newTcbPtr - RK_gTcbs);
    if (tid >= RK_NTHREADS)
    {
        kMemPartitionFree(&RK_gTaskPool, newTcbPtr);
        return (RK_ERR_ERROR);
    }

    RK_ERR err = kTaskInitTcb_(newTcbPtr, tid, taskFunc, argsPtr, stackBufPtr,
                               stackSize);
    if (err != RK_ERR_SUCCESS)
    {
        kMemPartitionFree(&RK_gTaskPool, newTcbPtr);
        return (err);
    }

    newTcbPtr->priority = priority;
    newTcbPtr->prioNominal = priority;
    newTcbPtr->preempt = preempt;
    kWriteTaskName_(newTcbPtr, taskName);

    *taskHandlePtr = newTcbPtr;
    pPid += 1U;

    if (RK_gRunPtr != NULL)
    {
        RK_ERR readyErr = kReadySwtch(newTcbPtr);
        if (readyErr < 0)
        {
            RK_MEMSET(newTcbPtr, 0, sizeof(RK_TCB));
            kMemPartitionFree(&RK_gTaskPool, newTcbPtr);
            *taskHandlePtr = NULL;
            pPid -= 1U;
            return (readyErr);
        }
    }

    RK_gTaskHandleByPid[tid] = newTcbPtr;
    RK_gTaskDynStackPartByPid[tid] = NULL;

    return (RK_ERR_SUCCESS);
}
#if ((RK_CONF_DYNAMIC_TASK == ON) && (RK_CONF_ASYNCH_MESG == ON))
/* Check whether any receive filter or queued message still refers to the
 * task's identity. */
static RK_BOOL kTaskReferencedByAsynchMesg_(RK_TCB const *taskPtr)
{
    for (UINT i = 0U; i < RK_NTHREADS; i++)
    {
        RK_TCB const *const receiverPtr = &RK_gTcbs[i];
        if ((receiverPtr->init != RK_TRUE) ||
            (receiverPtr->mesgEndpointPtr == NULL))
        {
            continue;
        }

        if (receiverPtr->mesgEndpointPtr->waitSenderPtr == taskPtr)
        {
            return (RK_TRUE);
        }

        RK_NODE const *nodePtr =
            receiverPtr->mesgEndpointPtr->mesgQueue.listDummy.nextPtr;
        while (nodePtr != &receiverPtr->mesgEndpointPtr->mesgQueue.listDummy)
        {
            RK_MESG const *const mesgPtr =
                K_GET_CONTAINER_ADDR(nodePtr, RK_MESG, mesgNode);
            if ((mesgPtr->sender == taskPtr) &&
                (mesgPtr->senderPid == taskPtr->tid))
            {
                return (RK_TRUE);
            }

            nodePtr = nodePtr->nextPtr;
            RK_COMPILER_BARRIER
        }
    }

    return (RK_FALSE);
}
#endif

#if (RK_CONF_DYNAMIC_TASK == ON)
/* Check for live references that would prevent safe task termination. */
static RK_BOOL kTaskHasDependents_(RK_TCB const *taskPtr)
{
    (VOID)taskPtr;

#if (RK_CONF_MAILBOX == ON)
    if ((taskPtr->ownedMailboxList.size != 0UL) ||
        (taskPtr->waitingMailboxPtr != NULL))
    {
        return (RK_TRUE);
    }
#endif

#if (RK_CONF_SYNCH_MESG == ON)
    /* Server bindings and pending transactions retain the task identity. */
    if (taskPtr->channelList.size != 0UL)
    {
        return (RK_TRUE);
    }
#endif

#if (RK_CONF_ASYNCH_MESG == ON)
    /*
     * Owned messages may still be applying a pool ceiling and must be freed or
     * transferred before the task can be destroyed safely.
     */
    if ((taskPtr->mesgEndpointPtr != NULL) &&
        ((taskPtr->mesgEndpointPtr->mesgQueue.size > 0U) ||
         (taskPtr->mesgEndpointPtr->waitingReceivers.size > 0U) ||
         (taskPtr->mesgEndpointPtr->ownedMesgList.size > 0U) ||
         (taskPtr->mesgEndpointPtr->waitSenderPtr != NULL) ||
         (taskPtr->mesgEndpointPtr->waitDestPtr != NULL) ||
         (taskPtr->mesgEndpointPtr->allocDestPtr != NULL)))
    {
        return (RK_TRUE);
    }

    if (kTaskReferencedByAsynchMesg_(taskPtr) == RK_TRUE)
    {
        return (RK_TRUE);
    }
#endif



    return (RK_FALSE);
}
#endif
RK_ERR kTaskInit(RK_TASK_HANDLE *taskHandlePtr, const RK_TASKENTRY taskFunc,
                 VOID *argsPtr, CHAR *const taskName,
                 RK_STACK *const stackBufPtr, const ULONG stackSize,
                 const RK_PRIO priority, const RK_OPTION preempt)
{
    if ((taskHandlePtr == NULL) || (taskFunc == NULL) || (taskName == NULL) ||
        (stackBufPtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    if (kIsISR())
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if ((preempt != RK_PREEMPT) && (preempt != RK_NO_PREEMPT))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_PARAM);
#endif
        return (RK_ERR_INVALID_PARAM);
    }
    /* remember higher number -> lower prio */
    if (priority > lowestPrio)
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_TASK_INVALID_PRIO);
#endif
        return (RK_ERR_INVALID_PRIO);
    }

    if (kTaskStackGeometryValid_(stackBufPtr, stackSize) == RK_FALSE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_PARAM);
#endif
        return (RK_ERR_INVALID_PARAM);
    }

    RK_CR_AREA
    RK_CR_ENTER

    RK_ERR err = kTaskPoolEnsureInit_(RK_NTHREADS);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }

    if (RK_gSystemTasksInit == RK_FALSE)
    {
        err = kTaskCreateFromPool_
        (
            &RK_gIdleTaskHandle, IdleTask, RK_NO_ARGS, "IdlTask", RK_gIdleStack,
            RK_CONF_IDLE_STACKSIZE, idleTaskPrio, RK_PREEMPT
        );
        if (err != RK_ERR_SUCCESS)
        {
            K_PANIC("Failed to create idle system task");
            RK_CR_EXIT
            return (err);
        }

#if (RK_CONF_POSTPROC == ON)
        err = kTaskCreateFromPool_
        (
            &RK_gPostProcTaskHandle, PostProcSysTask, RK_NO_ARGS, "PostProc",
            RK_gPostProcStack, RK_CONF_POSTPROC_STACKSIZE, RK_POSTPROC_SYSTASK_PRIO, RK_NO_PREEMPT
        );
        if (err != RK_ERR_SUCCESS)
        {
            K_PANIC("Failed to create post-processing system task");
            RK_CR_EXIT

            return (err);
        }
#endif
        /* mark system tasks as initialised */
        RK_gSystemTasksInit = RK_TRUE;
    }

    err = kTaskCreateFromPool_(taskHandlePtr, taskFunc, argsPtr, taskName,
                               stackBufPtr, stackSize,
                               priority, preempt);
    RK_CR_EXIT
    return (err);
}

#if (RK_CONF_DYNAMIC_TASK == ON)
RK_BOOL kTaskIsDynamic(RK_TCB const *const taskPtr)
{
    return (((taskPtr != NULL) && (taskPtr->tid < RK_NTHREADS) &&
             (RK_gTaskHandleByPid[taskPtr->tid] == taskPtr) &&
             (RK_gTaskDynStackPartByPid[taskPtr->tid] != NULL))
                ? RK_TRUE : RK_FALSE);
}

RK_ERR kTaskSpawn(RK_DYNAMIC_TASK_ATTR const *taskAttrPtr,
                  RK_TASK_HANDLE *taskHandlePtr)
{
    if ((taskAttrPtr == NULL) || (taskHandlePtr == NULL) ||
        (taskAttrPtr->taskFunc == NULL) || (taskAttrPtr->taskName == NULL) ||
        (taskAttrPtr->stackMemPtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    if (kIsISR())
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if ((taskAttrPtr->preempt != RK_PREEMPT) &&
        (taskAttrPtr->preempt != RK_NO_PREEMPT))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_PARAM);
#endif
        return (RK_ERR_INVALID_PARAM);
    }

    if (taskAttrPtr->priority > lowestPrio)
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_TASK_INVALID_PRIO);
#endif
        return (RK_ERR_INVALID_PRIO);
    }

    RK_MEM_PARTITION *stackMemPtr = taskAttrPtr->stackMemPtr;
    if ((stackMemPtr->objID != RK_MEMALLOC_KOBJ_ID) ||
        (stackMemPtr->init != RK_TRUE))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_OBJ);
#endif
        return (RK_ERR_INVALID_OBJ);
    }

    ULONG const stackSize = (stackMemPtr->blkSize / RK_WORD_SIZE);
    if ((stackSize < RK_MIN_STACKSIZE) || ((stackSize & 1U) != 0U))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_PARAM);
#endif
        return (RK_ERR_INVALID_PARAM);
    }

    RK_STACK *stackBufPtr = (RK_STACK *)kMemPartitionAlloc(stackMemPtr);
    if (stackBufPtr == NULL)
    {
        return (RK_ERR_TASK_POOL_EMPTY);
    }

    RK_BOOL locked = RK_FALSE;
    if ((RK_gRunPtr != NULL) && (RK_gRunPtr->preempt != RK_NO_PREEMPT))
    {
        kSchLock();
        locked = RK_TRUE;
    }

    *taskHandlePtr = NULL;
    RK_ERR err = kTaskInit(taskHandlePtr,
                           taskAttrPtr->taskFunc,
                           taskAttrPtr->argsPtr,
                           taskAttrPtr->taskName,
                           stackBufPtr,
                           stackSize,
                           taskAttrPtr->priority,
                           taskAttrPtr->preempt);

    if (err == RK_ERR_SUCCESS)
    {
        RK_TID tid = (*taskHandlePtr)->tid;
        if (tid >= RK_NTHREADS)
        {
            err = RK_ERR_ERROR;
        }
        else
        {
            RK_gTaskDynStackPartByPid[tid] = stackMemPtr;
        }
    }

    if (locked == RK_TRUE)
    {
        kSchUnlock();
    }

    if (err != RK_ERR_SUCCESS)
    {
        kMemPartitionFree(stackMemPtr, stackBufPtr);
    }
    return (err);
}


RK_ERR kTaskTerminateSelf(VOID)
{
    if (kIsISR())
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if ((RK_gRunPtr == NULL) || (RK_gRunPtr->tid <= RK_POSTPROC_TASK_ID))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_OBJ);
#endif
        return (RK_ERR_INVALID_OBJ);
    }

    return (kTaskTerminate(&RK_gTaskHandleByPid[RK_gRunPtr->tid]));
}

RK_ERR kTaskTerminate(RK_TASK_HANDLE *taskHandlePtr)
{
    RK_CR_AREA
    RK_CR_ENTER

    if ((taskHandlePtr == NULL) || (*taskHandlePtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_OBJ_NULL);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (RK_gTaskPoolInit == RK_FALSE)
    {
        K_PANIC("Task pool not initialised");
        kErrHandler(RK_FAULT_TASK_POOL_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_TASK_POOL_NOT_INIT);
    }

    if (kIsISR())
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    RK_TCB *taskPtr = *taskHandlePtr;
    if (taskPtr->init != RK_TRUE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    RK_TID const taskPid = taskPtr->tid;
    if ((taskPid <= RK_POSTPROC_TASK_ID) || (taskPid >= RK_NTHREADS))
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    /* Only runtime-spawned tasks are terminable. */
    if (kTaskIsDynamic(taskPtr) == RK_FALSE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        kErrHandler(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

#if (RK_CONF_MUTEX == ON)
    if ((taskPtr->ownedMutexList.size != 0U) ||
        (taskPtr->waitingForMutexPtr != NULL))
    {
        RK_CR_EXIT
        return (RK_ERR_TASK_INVALID_ST);
    }
#endif

    if (kTaskHasDependents_(taskPtr) == RK_TRUE)
    {
        RK_CR_EXIT
        return (RK_ERR_TASK_INVALID_ST);
    }

#if (RK_CONF_BROADCAST_MESG == ON)
    if ((taskPtr->broadcastCeilingPtr != NULL) ||
        (taskPtr->broadcastWaitingPtr != NULL))
    {
        RK_CR_EXIT
        return (RK_ERR_TASK_INVALID_ST);
    }
#endif

    /* if task is running, defer termination to the post-processing sys task */
    if (taskPtr->status == RK_RUNNING)
    {
        if (taskPtr != RK_gRunPtr)
        {
            RK_CR_EXIT
            return (RK_ERR_TASK_INVALID_ST);
        }

        RK_TASK_HANDLE *slotHandlePtr = &RK_gTaskHandleByPid[taskPtr->tid];
        RK_ERR deferErr = kPostProcJobEnq(RK_POSTPROC_JOB_TASK_TERMINATE,
                                          (VOID *)slotHandlePtr, 0U);
        if (deferErr != RK_ERR_SUCCESS)
        {

            K_PANIC("Failed to defer task termination to\
                post-processing system task");

            RK_CR_EXIT

            return (deferErr);
        }

        if (taskHandlePtr != slotHandlePtr)
        {
            *taskHandlePtr = NULL;
        }

        RK_TASK_STATUS_CHANGE(RK_TASK_TERMINATING);
        kPendCtxSwtch();
        RK_CR_EXIT
        return (RK_ERR_SUCCESS);
    }

    switch (taskPtr->status)
    {
        case RK_READY:
            if ((taskPtr->tcbNode.nextPtr != NULL) &&
                (taskPtr->tcbNode.prevPtr != NULL))
            {
                RK_TCB *remPtr = taskPtr;
                kTCBQRem(&RK_gReadyQueue[taskPtr->priority], &remPtr);
            }
            break;

        case RK_SLEEPING_DELAY:
        case RK_SLEEPING_RELEASE:
        case RK_SLEEPING_UNTIL:
        case RK_SLEEPING_EV_FLAG:
            if (kTimeoutNodeIsArmed(&taskPtr->timeoutNode) == RK_TRUE)
            {
                RK_ERR err = kRemoveTimeoutNode(&taskPtr->timeoutNode);
                if (err != RK_ERR_SUCCESS)
                {
                    RK_CR_EXIT
                    return (err);
                }
            }
            break;

        case RK_TASK_TERMINATING:
        case RK_SELF_SUSPENDED:
            break;

        default:
            RK_CR_EXIT
            return (RK_ERR_TASK_INVALID_ST);
    }


#if (RK_CONF_ASYNCH_MESG == ON)
    if (taskPtr->mesgEndpointPtr != NULL)
    {
        RK_ERR const err = kMesgEndpointDestroy(taskPtr->mesgEndpointPtr);
        K_ASSERT(err == RK_ERR_SUCCESS);
        if (err != RK_ERR_SUCCESS)
        {
            RK_CR_EXIT
            return (err);
        }
    }
#endif

#if (RK_CONF_SYNCH_MESG == ON)
    kListInit(&taskPtr->channelList);
    taskPtr->waitingChannelPtr = NULL;
#endif


    RK_TID const slotPid = taskPid;
    RK_STACK *stackBufPtr = NULL;
    RK_MEM_PARTITION *stackMemPtr = NULL;
    if (slotPid < RK_NTHREADS)
    {
        stackMemPtr = RK_gTaskDynStackPartByPid[slotPid];
        if (stackMemPtr != NULL)
        {
            stackBufPtr = taskPtr->stackBufPtr;
        }
    }

    RK_MEMSET(taskPtr, 0, sizeof(RK_TCB));
    RK_ERR err = kMemPartitionFree(&RK_gTaskPool, taskPtr);
    if (err == RK_ERR_SUCCESS)
    {
        if ((stackBufPtr != NULL) && (stackMemPtr != NULL))
        {
            RK_ERR stackErr = kMemPartitionFree(stackMemPtr, stackBufPtr);
            if (stackErr != RK_ERR_SUCCESS)
            {
                K_PANIC("Failed to free task spawn stack block");
            }
        }

        RK_gTaskDynStackPartByPid[slotPid] = NULL;
        RK_gTaskHandleByPid[slotPid] = NULL;
        taskPtr->status = RK_TASK_TERMINATED;
        taskPtr->tid = slotPid;
        taskPtr->init = RK_FALSE;
        if (pPid > 0U)
        {
            pPid -= 1U;
        }
        *taskHandlePtr = NULL;
    }
    RK_CR_EXIT
    return (err);
}
#endif

RK_TASK_HANDLE kTaskGetRunningHandle(VOID)
{
    return (RK_gRunPtr);
}

RK_TID kTaskGetID(RK_TASK_HANDLE taskHandle)
{
    return (taskHandle->tid);
}

const CHAR *kTaskGetRunningName(VOID)
{
    return (kTaskGetRunningHandle()->taskName);
}

RK_ERR kTaskGetName(RK_TASK_HANDLE taskHandle, CHAR *buf)
{
    if (buf == NULL || taskHandle == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    UINT i = 0;
    CHAR *name = &taskHandle->taskName[0];
    while (*name != '\0')
    {
        *buf++ = *name++;
        i++;
        if (i >= RK_OBJ_MAX_NAME_LEN)
        {
            break;
        }
    }
    return (RK_ERR_SUCCESS);
}

RK_PRIO kTaskGetPrio(RK_TASK_HANDLE taskHandle)
{
    return (taskHandle->priority);
}

/******************************************************************************/
/* KERNEL INITIALISATION                                                      */
/******************************************************************************/
/* Reset the kernel's tick and wrap counters during startup. */
static VOID kInitRunTime_(VOID)
{
    RK_gRunTime.globalTick = 0UL;
    RK_gRunTime.nWraps = 0UL;
}
/* initialise the scheduler's ready queues and reset their bitmap. */
static RK_ERR kInitQueues_(VOID)
{
    RK_gReadyBitmask = 0U;
    RK_gReadyPos = 0U;
    for (ULONG i = 0; i < (RK_RDYQSIZ); i++)
    {
        RK_ERR err = kTCBQInit(&RK_gReadyQueue[i]);
        if (err != RK_ERR_SUCCESS)
        {
            return (err);
        }
    }
    return (RK_ERR_SUCCESS);
}

extern VOID kApplicationInit(VOID);

RK_FUNC_WEAK
VOID kApplicationInit(VOID)
{
    K_ERR_HANDLER(RK_FAULT_MISSING_APPLICATION_INIT);
    K_PANIC("MISSING APPLICATION INIT");
}

VOID kInit(VOID)
{

    if (!kIsValidVersion())
    {
        K_PANIC("ERROR: INVALID KERNEL VERSION");
    }

    if (kInitQueues_() != RK_ERR_SUCCESS)
    {
        K_PANIC("FAILED TO INITIALISE READY QUEUES");
    }

    if (kTaskPoolEnsureInit_(RK_NTHREADS) != RK_ERR_SUCCESS)
    {
        K_PANIC("FAILED TO INITIALISE TASK POOL");
    }

    kApplicationInit();

    RK_DSB

    if ((RK_gSystemTasksInit == RK_FALSE) || (RK_gIdleTaskHandle == NULL)
#if (RK_CONF_POSTPROC == ON)
        || (RK_gPostProcTaskHandle == NULL)
#endif
    )
    {
        K_PANIC("SYSTEM TASKS NOT INITIALISED");
    }

    RK_ISB

    kInitRunTime_();
    highestPrio = idleTaskPrio;

    for (volatile ULONG i = 0; i < RK_NTHREADS; i++)
    {
        if ((RK_gTcbs[i].init == RK_TRUE) && (RK_gTcbs[i].status == RK_TCB_INITIALISED) &&
            (RK_gTcbs[i].priority < highestPrio))
        {
            highestPrio = RK_gTcbs[i].priority;
        }
    }

    for (volatile ULONG i = 0; i < RK_NTHREADS; i++)
    {
        if ((RK_gTcbs[i].init == RK_TRUE) && (RK_gTcbs[i].status == RK_TCB_INITIALISED))
        {
            RK_ERR err = kTCBQEnq(&RK_gReadyQueue[RK_gTcbs[i].priority], &RK_gTcbs[i]);
            if (err == RK_ERR_SUCCESS)
            {
                RK_gTcbs[i].status = RK_READY;
            }
        }
    }

    kTCBQDeq(&RK_gReadyQueue[highestPrio], &RK_gRunPtr);
    RK_gSchLock = RK_gRunPtr->schLock;
    if (RK_gTcbs[RK_IDLETASK_ID].priority != lowestPrio + 1)
    {
        K_PANIC("INVALID PRIORITY: %s : %d\r\n", RK_gRunPtr->taskName,
                RK_gRunPtr->priority);
    }
    if (RK_gSysTickInterval == 0)
    {
        K_PANIC("INVALID SYSTICK INTERVAL: %ld\r\n", RK_gSysTickInterval);
    }
#if (RK_CONF_POSTPROC == OFF)
    /* PostProc normally starts SysTick. All ready queues are now populated. */
    RK_REG_SYSTICK_CTRL |= 0x01UL;
#endif
    RK_DSB
    RK_EN_IRQ
    RK_ISB
    /* calls low-level scheduler for start-up */
    RK_STUP
}

/******************************************************************************/
/* TASK SWITCHING LOGIC                                                       */
/******************************************************************************/
/* Get the highest ready priority from the bitmap, falling back to idle when
 * it is empty. */
static inline RK_PRIO kCalcNextTaskPrio_(VOID)
{
    ULONG const ready = RK_gReadyBitmask;
    if (ready == 0UL)
    {
        return (idleTaskPrio);
    }

    ULONG const first = ready & -ready;
#ifndef NDEBUG
    RK_gReadyPos = first;
#endif
    return (RK_PRIO)__getReadyPrio(first);
}

VOID kSwtch(VOID)
{
    RK_TCB *currRK_gRunPtr = RK_gRunPtr;
    RK_TCB *nextRK_gRunPtr = NULL;

    /* PendSV normally selects from the ready queues with IRQs masked.
     * A blocked PostProc callback may depend on task timeouts to make
     * progress, so PendSV drains due expirations when PostProc cannot.
     * Allow IRQs around this work, which takes its own critical sections. */
    if ((kTimeoutsDue() == RK_TRUE) && (kPostProcCanDrainTimeouts() == RK_FALSE))
    {
        RK_EN_IRQ
        kProcessExpiredTimeouts();
        RK_DIS_IRQ
        /* Re-evaluate dispatch with the updated ready queues. The timeout
         * work may have completed without requiring a different task. */
        if ((currRK_gRunPtr->status == RK_RUNNING) &&
            !currRK_gRunPtr->yield &&
            (kTickDispatchDecision_(RK_TRUE) == 0U))
        {
            return;
        }
    }

    /* A blocked task has already left RUNNING. Consume its request without
     * requeueing it. A locked running task must retain the request. */
    if ((currRK_gRunPtr->status == RK_RUNNING) && (RK_gSchLock != 0U))
    {
        kDeferCtxSwtch_();
        return;
    }
    RK_BOOL const yielded = currRK_gRunPtr->yield;
    currRK_gRunPtr->yield = RK_FALSE;
    RK_PRIO const nextTaskPrio = kCalcNextTaskPrio_();
    if (currRK_gRunPtr->status == RK_RUNNING)
    {
        /* A peer can disappear before the outermost scheduler unlock. */
        if (nextTaskPrio > currRK_gRunPtr->priority)
        {
            return;
        }
        if (yielded && (nextTaskPrio == currRK_gRunPtr->priority))
        {
            /* A peer is already queued, so the ready bit stays set. */
            kListAddTail(&RK_gReadyQueue[nextTaskPrio], &currRK_gRunPtr->tcbNode);
            RK_TASK_STATUS_CHANGE(RK_READY);
        }
        else
        {
            /* A higher priority task may have arrived since kYield(). */
            kPreemptRunningTask_();
        }
    }

    kTCBQDeq(&RK_gReadyQueue[nextTaskPrio], &nextRK_gRunPtr);

    if (nextRK_gRunPtr == NULL)
    {
        K_PANIC("NULL READY TASK POINTER\r\n");
    }
    currRK_gRunPtr->schLock = RK_gSchLock;
    RK_gRunPtr = nextRK_gRunPtr;
    RK_gSchLock = RK_gRunPtr->schLock;
}
/* Return the interrupted task to the head of its priority queue, behind a
 * pending PostProc at the same priority. */
static inline VOID kPreemptRunningTask_(VOID)
{
    RK_TCBQ *const queue = &RK_gReadyQueue[RK_gRunPtr->priority];
#if (RK_CONF_POSTPROC == ON)
    if ((RK_gRunPtr->priority == RK_POSTPROC_SYSTASK_PRIO) && (queue->size != 0UL) &&
        (kTCBQPeek(queue) == RK_gPostProcTaskHandle))
    {
        /* PostProc is ahead of user tasks at its own priority. */
        kListInsertAfter(queue, &RK_gPostProcTaskHandle->tcbNode,
                         &RK_gRunPtr->tcbNode);
    }
    else
#endif
    {
        kTCBQJam(queue, RK_gRunPtr);
    }
    RK_COMPILER_BARRIER
    RK_gRunPtr->status = RK_READY;
}

/* Compare the ready head with the running task, giving PostProc precedence
 * at its own priority. */
static inline RK_BOOL kReadyTaskPreemptsRunning_(VOID)
{
    RK_PRIO const readyPrio = kCalcNextTaskPrio_();

    if (readyPrio < RK_gRunPtr->priority)
    {
        return (RK_TRUE);
    }

    if (readyPrio > RK_gRunPtr->priority)
    {
        return (RK_FALSE);
    }

#if (RK_CONF_POSTPROC == ON)
    /* PostProc precedes user tasks at its own priority. */
    if ((readyPrio == RK_POSTPROC_SYSTASK_PRIO) &&
        (RK_gRunPtr->tid != RK_POSTPROC_TASK_ID))
    {
        RK_TCB const *const readyHead = kTCBQPeek(&RK_gReadyQueue[readyPrio]);
        if ((readyHead != NULL) && (readyHead->tid == RK_POSTPROC_TASK_ID))
        {
            return (RK_TRUE);
        }
    }

#endif
    return (RK_FALSE);
}

#define kTickRequestCtxtSwtch_()\
do{\
RK_gPendingCtxtSwtch = 0U;\
RK_COMPILER_BARRIER\
}while(0)


/* Decide whether the current tick requires a PendSV request. A running
 * preemptible task can be displaced when tick processing has made more
 * urgent work ready. PostProc has precedence at its own priority. Equal
 * priority user tasks rotate on yield or block. A scheduler lock defers
 * preemption until unlock, while a blocked task requires dispatch. */
RK_FORCE_INLINE
static inline UINT kTickDispatchDecision_(RK_BOOL const tickMadeTaskReady)
{
    if (RK_gRunPtr->status != RK_RUNNING)
    {
        if ((RK_gRunPtr->status == RK_READY) && (RK_gSchLock > 0U))
        {
            kDeferCtxSwtch_();
            return (0U);
        }

        /* A blocking transition may already have requested PendSV before
         * SysTick interrupted the exception return. Keep that request. */
        if ((RK_REG_SCB_ICSR & (1UL << 28U)) != 0UL)
        {
            return (0U);
        }

        kTickRequestCtxtSwtch_();
        return (1U);
    }

    /* SysTick can arrive after kYield() and before PendSV. Preserve a
     * pending switch or request it if the task can dispatch now. */
    if (RK_gRunPtr->yield && (RK_gSchLock == 0U))
    {
        return ((RK_REG_SCB_ICSR & (1UL << 28U)) == 0UL);
    }

    if (tickMadeTaskReady == RK_FALSE)
    {
        return (0U);
    }

    if (RK_gRunPtr->preempt == RK_NO_PREEMPT)
    {
        return (0U);
    }

    if (kReadyTaskPreemptsRunning_() == RK_FALSE)
    {
        return (0U);
    }

    if (RK_gSchLock > 0U)
    {
        kDeferCtxSwtch_();
        return (0U);
    }

    kTickRequestCtxtSwtch_();
    return (1U);
}
/******************************************************************************/
/* TICK MANAGEMENT                                                            */
/******************************************************************************/

/* Separate delta lists for task delays/bounded waits and callout timers. */
volatile RK_TIMEOUT_NODE *RK_gTimeOutListHeadPtr = NULL;
volatile RK_TIMEOUT_NODE *RK_gTimerListHeadPtr = NULL;

/* Called by SysTick_Handler once per serviced tick. Limit expiry processing
 * to constant-time list checks and at most one sleep expiry.
 * Task timeout and callout deadlines are advanced independently.
 *
 *   SysTick
 *      +-- lone plain sleep -------> ready queue
 *      +-- other task expiries ----> PostProc or PendSV --> ready queue
 *      +-- due callouts -----------> PostProc (callbacks and reload)
 *
 * A return value of 1 requests PendSV from the exception handler. PendSV
 * performs the actual task selection and context switch. */
UINT kTickHandler(VOID)
{
#if (RK_CONF_POSTPROC == ON)
    RK_TASK_EVENT postProcFlags = 0U;
#endif
    RK_BOOL tickMadeTaskReady = RK_FALSE;
    RK_BOOL deferToPendSV = RK_FALSE;
    RK_CR_AREA
    RK_CR_ENTER
    RK_gRunTime.globalTick += 1UL;
    /* Tick subtraction assumes the natural unsigned modulus, including MAX. */
    if (RK_gRunTime.globalTick == 0UL)
    {
        RK_gRunTime.nWraps += 1UL;
    }
    kTraceTick();

    if ((RK_gTimeOutListHeadPtr != NULL) && (kHandleTimeoutList() == RK_TRUE))
    {
        /* A single sleep can be unlinked and made ready immediately,
         * allowing direct dispatch to the sleeper at exception exit. */
        if (kWakeSingleExpiredSleep() == RK_TRUE)
        {
            tickMadeTaskReady = RK_TRUE;
        }
#if (RK_CONF_POSTPROC == ON)
        else if (kPostProcCanDrainTimeouts() == RK_TRUE)
        {
            /* Delegate batch expiry, object cleanup and priority repair to
             * the non-preemptible PostProc task. */
            postProcFlags |= RK_POSTPROC_TIMEOUT_SIG;
        }
#endif
        else
        {
            /* PendSV drains the batch when PostProc is absent or blocked. */
            deferToPendSV = RK_TRUE;
        }
    }

#if (RK_CONF_CALLOUT_TIMER == ON)
    /* Stop the callout list's head at zero and signal PostProc to remove
     * expired timers, invoke callbacks and reload periodic timers. */
    if (RK_gTimerListHeadPtr != NULL)
    {
        if (RK_gTimerListHeadPtr->dtick > 0UL)
        {
            --RK_gTimerListHeadPtr->dtick;
        }

        if (RK_gTimerListHeadPtr->dtick == 0UL)
        {
            postProcFlags |= RK_POSTPROC_TIMER_SIG;
        }
    }
#endif
#if (RK_CONF_POSTPROC == ON)
    if (postProcFlags != 0U)
    {
        /* Latch both kinds of deferred work together. PostProc is made
         * ready if it is waiting for internal work, and the dispatch
         * decision then uses the updated ready queues. */
        kPostProcSignalFromTick(postProcFlags);
        tickMadeTaskReady = RK_TRUE;
    }
#endif
    RK_CR_EXIT
    return (deferToPendSV ? 1U : kTickDispatchDecision_(tickMadeTaskReady));
}
