/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/** VERSION: V0.95.0  | www.rkernel0.org                                      */
/******************************************************************************/
/* COMPONENT: KERNEL OBJECT QUERIES                                           */
/******************************************************************************/

#define RK_SOURCE_CODE
#include <kquery.h>
#include <ksch.h>
#include <ktimer.h>
#include <kmem.h>
#include <ksema.h>
#include <kmutex.h>
#include <ksleepq.h>
#include <kmailbox.h>
#include <ktaskevents.h>
#include <kbroadcastmesg.h>
#include <kerr.h>
#include <kstring.h>

#if (RK_CONF_ERR_CHECK == ON)
static RK_ERR kQueryFault_(RK_ERR const err)
{
    switch (err)
    {
        case RK_ERR_OBJ_NULL: K_ERR_HANDLER(RK_FAULT_OBJ_NULL); break;
        case RK_ERR_INVALID_OBJ: K_ERR_HANDLER(RK_FAULT_INVALID_OBJ); break;
        case RK_ERR_OBJ_NOT_INIT: K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT); break;
        case RK_ERR_INVALID_ISR_PRIMITIVE:
            K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE); break;
        default: break;
    }
    return (err);
}
#endif

/* A typed query supplies its expected identifier. A generic query selects the
 * union member from the object's leading identifier. Read all fields under the
 * same interrupt mask to obtain one consistent snapshot. */
static RK_ERR kQuery_(VOID const *const kobjPtr, RK_OBJ_ID const expectedID,
                      RK_QUERY_INFO *const infoPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    if ((kobjPtr == NULL) || (infoPtr == NULL))
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_OBJ_NULL));
    }
    if ((expectedID != RK_INVALID_KOBJ) &&
        (*(RK_OBJ_ID const *)kobjPtr != expectedID))
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_INVALID_OBJ));
    }
#endif
    RK_OBJ_ID const objID = (expectedID == RK_INVALID_KOBJ) ?
                               *(RK_OBJ_ID const *)kobjPtr : expectedID;
    CHAR const *namePtr = NULL;
    RK_ERR err = RK_ERR_SUCCESS;

    switch (objID)
    {
        case RK_MEMALLOC_KOBJ_ID:
        {
            RK_MEM_PARTITION const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.memPartition.poolPtr = objPtr->poolPtr;
            infoPtr->data.memPartition.blkSize = objPtr->blkSize;
            infoPtr->data.memPartition.nMaxBlocks = objPtr->nMaxBlocks;
            infoPtr->data.memPartition.nFreeBlocks = objPtr->nFreeBlocks;
            infoPtr->data.memPartition.waitingTasks = objPtr->waitingQueue.size;
#if (RK_CONF_ASYNCH_MESG == ON)
            infoPtr->data.memPartition.mesgPrioCeiling = objPtr->mesgPrioCeiling;
            infoPtr->data.memPartition.mesgPrioCeilingEnabled = objPtr->mesgPrioCeilingEnabled;
#endif
            break;
        }
#if (RK_CONF_SEMAPHORE == ON)
        case RK_SEMAPHORE_KOBJ_ID:
        {
            RK_SEMAPHORE const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.semaphore.value = objPtr->value;
            infoPtr->data.semaphore.maxValue = objPtr->maxValue;
            infoPtr->data.semaphore.waitOrder = objPtr->waitOrder;
            infoPtr->data.semaphore.waitingTasks = objPtr->waitingQueue.size;
            break;
        }
#endif
#if (RK_CONF_MUTEX == ON)
        case RK_MUTEX_KOBJ_ID:
        {
            RK_MUTEX const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.mutex.lock = objPtr->lock;
            infoPtr->data.mutex.protocol = objPtr->protocol;
            infoPtr->data.mutex.mutexPrioCeiling = objPtr->mutexPrioCeiling;
            infoPtr->data.mutex.ownerPtr = objPtr->ownerPtr;
            infoPtr->data.mutex.waitingTasks = objPtr->waitingQueue.size;
            break;
        }
#endif
#if (RK_CONF_SLEEP_QUEUE == ON)
        case RK_SLEEPQ_KOBJ_ID:
        {
            RK_SLEEP_QUEUE const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.sleepQueue.waitingTasks = objPtr->waitingQueue.size;
            infoPtr->data.sleepQueue.waitOrder = objPtr->waitOrder;
            infoPtr->data.sleepQueue.lostSignals = objPtr->lostSignals;
            break;
        }
#endif
#if (RK_CONF_BARRIER == ON)
        case RK_BARRIER_KOBJ_ID:
        {
            RK_BARRIER const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.barrier.parties = objPtr->parties;
            infoPtr->data.barrier.arrived = objPtr->arrived;
            infoPtr->data.barrier.generation = objPtr->generation;
            infoPtr->data.barrier.waitingTasks = objPtr->waitingQueue.size;
            infoPtr->data.barrier.barrierPrioCeiling = objPtr->barrierPrioCeiling;
            infoPtr->data.barrier.barrierPrioCeilingEnabled = objPtr->barrierPrioCeilingEnabled;
            break;
        }
#endif
#if (RK_CONF_MAILBOX == ON)
        case RK_MAILBOX_KOBJ_ID:
        {
            RK_MAILBOX const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.mailbox.owner = objPtr->owner;
            infoPtr->data.mailbox.bufPtr = objPtr->bufPtr;
            infoPtr->data.mailbox.mesgWords = objPtr->mesgWords;
            infoPtr->data.mailbox.full = objPtr->full;
            infoPtr->data.mailbox.nItems = objPtr->nItems;
            infoPtr->data.mailbox.waitingSenders = objPtr->waitingSenders.size;
            infoPtr->data.mailbox.waitingReceivers = objPtr->waitingReceivers.size;
            infoPtr->data.mailbox.sendNotifyCbk = objPtr->sendNotifyCbk;
            infoPtr->data.mailbox.recvNotifyCbk = objPtr->recvNotifyCbk;
            break;
        }
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
        case RK_BROADCAST_MESG_KOBJ_ID:
        {
            RK_BROADCAST_MESG const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.broadcastMesg.bufPtr = objPtr->bufPtr;
            infoPtr->data.broadcastMesg.mesgWords = objPtr->mesgWords;
            infoPtr->data.broadcastMesg.waitingReceivers = kBroadcastMesgCountWaiters(objPtr);
            infoPtr->data.broadcastMesg.waitingSenders = objPtr->waitingSenders.size;
            infoPtr->data.broadcastMesg.activeReceivers = objPtr->activeReceivers;
            infoPtr->data.broadcastMesg.joinedTasks = objPtr->joinedTasks;
            infoPtr->data.broadcastMesg.waitCalls = objPtr->waitCalls;
            infoPtr->data.broadcastMesg.prioCeiling = objPtr->prioCeiling;
            infoPtr->data.broadcastMesg.prioCeilingEnabled = objPtr->prioCeilingEnabled;
            break;
        }
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
        case RK_MESG_ENDPOINT_KOBJ_ID:
        {
            RK_MESG_ENDPOINT const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.mesgEndpoint.mode = objPtr->mode;
            infoPtr->data.mesgEndpoint.task = objPtr->task;
            infoPtr->data.mesgEndpoint.queuedMessages = objPtr->mesgQueue.size;
            infoPtr->data.mesgEndpoint.ownedMessages = objPtr->ownedMesgList.size;
            infoPtr->data.mesgEndpoint.waitingReceivers = objPtr->waitingReceivers.size;
            infoPtr->data.mesgEndpoint.waitSenderPtr = objPtr->waitSenderPtr;
            infoPtr->data.mesgEndpoint.waitingAllocation = (RK_BOOL)(objPtr->allocDestPtr != NULL);
            infoPtr->data.mesgEndpoint.waitStatus = objPtr->waitStatus;
            break;
        }
#endif
#if (RK_CONF_SYNCH_MESG == ON)
        case RK_CHANNEL_KOBJ_ID:
        {
            RK_CHANNEL const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.channel.mode = objPtr->mode;
            infoPtr->data.channel.state = objPtr->state;
            infoPtr->data.channel.sender = objPtr->sender;
            infoPtr->data.channel.receiver = objPtr->receiver;
            infoPtr->data.channel.receiverWaiting = objPtr->receiverWaiting;
            infoPtr->data.channel.requestPtr = objPtr->requestPtr;
            infoPtr->data.channel.requestBytes = objPtr->requestBytes;
            infoPtr->data.channel.senderStatus = objPtr->senderStatus;
            if (objPtr->mode == SYNCH_SEND)
            {
                infoPtr->data.channel.transfer.send.recvPtr = objPtr->data.send.recvPtr;
                infoPtr->data.channel.transfer.send.capacity = objPtr->data.send.capacity;
                infoPtr->data.channel.transfer.send.bytesPtr = objPtr->data.send.bytesPtr;
            }
            else
            {
                infoPtr->data.channel.transfer.invocation.replyPtr = objPtr->data.invocation.replyPtr;
                infoPtr->data.channel.transfer.invocation.replyCapacity = objPtr->data.invocation.replyCapacity;
                infoPtr->data.channel.transfer.invocation.replyBytesPtr = objPtr->data.invocation.replyBytesPtr;
                infoPtr->data.channel.transfer.invocation.callId = objPtr->data.invocation.callId;
                infoPtr->data.channel.transfer.invocation.acceptedPriority = objPtr->data.invocation.acceptedPriority;
            }
            break;
        }
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
        case RK_TIMER_KOBJ_ID:
        {
            RK_TIMER const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.timer.active = kTimeoutNodeIsArmed(&objPtr->timeoutNode);
            infoPtr->data.timer.reload = objPtr->reload;
            infoPtr->data.timer.phase = objPtr->phase;
            infoPtr->data.timer.period = objPtr->period;
            infoPtr->data.timer.nextTime = objPtr->nextTime;
            infoPtr->data.timer.funPtr = objPtr->funPtr;
            infoPtr->data.timer.argsPtr = objPtr->argsPtr;
            break;
        }
#endif
#if (RK_CONF_MRM == ON)
        case RK_MRM_KOBJ_ID:
        {
            RK_MRM const *const objPtr = kobjPtr;
#if (RK_CONF_ERR_CHECK == ON)
            if (objPtr->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = objPtr->objName;
            infoPtr->data.mrm.publisherHandle = objPtr->publisherHandle;
            infoPtr->data.mrm.currBufPtr = objPtr->currBufPtr;
            infoPtr->data.mrm.size = objPtr->size;
            infoPtr->data.mrm.nMaxBuffers = objPtr->mrmMem.nMaxBlocks;
            infoPtr->data.mrm.nFreeBuffers = objPtr->mrmMem.nFreeBlocks;
            infoPtr->data.mrm.nFreeDataBlocks = objPtr->mrmDataMem.nFreeBlocks;
            infoPtr->data.mrm.currentUsers = (objPtr->currBufPtr != NULL) ? objPtr->currBufPtr->nUsers : 0UL;
            infoPtr->data.mrm.currentReserved = (objPtr->currBufPtr != NULL) ? objPtr->currBufPtr->reserved : RK_FALSE;
            break;
        }
#endif
        default:
            err = RK_ERR_INVALID_OBJ;
            break;
    }
    if (err == RK_ERR_SUCCESS)
    {
        infoPtr->objID = objID;
        infoPtr->objPtr = kobjPtr;
        RK_MEMCPY(infoPtr->objName, namePtr, sizeof(infoPtr->objName));
    }
    RK_CR_EXIT
#if (RK_CONF_ERR_CHECK == ON)
    if (err != RK_ERR_SUCCESS)
        return (kQueryFault_(err));
#endif
    return (err);
}

RK_ERR kQuery(VOID const *const kobjPtr, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobjPtr, RK_INVALID_KOBJ, infoPtr));
}

RK_ERR kMemPartitionQuery(RK_MEM_PARTITION const *const kobjPtr,
                          RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobjPtr, RK_MEMALLOC_KOBJ_ID, infoPtr));
}

#if (RK_CONF_SEMAPHORE == ON)
RK_ERR kSemaphoreQuery(RK_SEMAPHORE const *const kobjPtr, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobjPtr, RK_SEMAPHORE_KOBJ_ID, infoPtr));
}
#endif

#if (RK_CONF_MUTEX == ON)
RK_ERR kMutexQuery(RK_MUTEX const *const kobjPtr, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobjPtr, RK_MUTEX_KOBJ_ID, infoPtr));
}
#endif

#if (RK_CONF_SLEEP_QUEUE == ON)
RK_ERR kSleepQueueQuery(RK_SLEEP_QUEUE const *const kobjPtr, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobjPtr, RK_SLEEPQ_KOBJ_ID, infoPtr));
}
#endif

#if (RK_CONF_MAILBOX == ON)
RK_ERR kMailboxQuery(RK_MAILBOX const *const mboxPtr, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(mboxPtr, RK_MAILBOX_KOBJ_ID, infoPtr));
}
#endif

#if (RK_CONF_BROADCAST_MESG == ON)
RK_ERR kBroadcastMesgQuery(RK_BROADCAST_MESG const *const kobjPtr,
                           RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobjPtr, RK_BROADCAST_MESG_KOBJ_ID, infoPtr));
}
#endif

/* Task handles are TCB pointers; their first member is the saved stack
 * pointer. Event queries use the task tag explicitly. */
RK_ERR kEventQuery(RK_TASK_HANDLE const taskHandle, RK_QUERY_INFO *const infoPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    if (infoPtr == NULL)
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_OBJ_NULL));
    }
    if (kIsISR() && (taskHandle == NULL))
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_INVALID_ISR_PRIMITIVE));
    }
#endif
    RK_TCB const *const taskPtr = (taskHandle != NULL) ? taskHandle : RK_gRunPtr;
#if (RK_CONF_ERR_CHECK == ON)
    if (taskPtr == NULL)
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_OBJ_NULL));
    }
    if (taskPtr->init != RK_TRUE)
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_OBJ_NOT_INIT));
    }
#endif
    infoPtr->objID = RK_TASKHANDLE_KOBJ_ID;
    infoPtr->objPtr = taskPtr;
    RK_MEMCPY(infoPtr->objName, taskPtr->taskName, sizeof(infoPtr->objName));
    infoPtr->data.task.tid = taskPtr->tid;
    infoPtr->data.task.status = taskPtr->status;
    infoPtr->data.task.priority = taskPtr->priority;
    infoPtr->data.task.prioNominal = taskPtr->prioNominal;
    infoPtr->data.task.runCnt = taskPtr->runCnt;
    infoPtr->data.task.lostSignals = taskPtr->lostSignals;
    infoPtr->data.task.preempt = taskPtr->preempt;
    infoPtr->data.task.schLock = taskPtr->schLock;
    infoPtr->data.task.stackSize = taskPtr->stackSize;
    infoPtr->data.task.timeOut = taskPtr->timeOut;
    infoPtr->data.task.flagsCurr = taskPtr->flagsCurr;
    infoPtr->data.task.flagsReq = taskPtr->flagsReq;
    infoPtr->data.task.flagsOpt = taskPtr->flagsOpt;
#if (RK_CONF_SLEEP_RELEASE == ON)
    infoPtr->data.task.wakeTime = taskPtr->wakeTime;
#endif
#if ((RK_CONF_SLEEP_RELEASE == ON) || (RK_CONF_SLEEP_UNTIL == ON))
    infoPtr->data.task.overrunCount = taskPtr->overrunCount;
#endif
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
