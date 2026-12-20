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
static RK_ERR kQuery_(VOID const *const kobj, RK_OBJ_ID const expectedID,
                      RK_QUERY_INFO *const infoPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    if ((kobj == NULL) || (infoPtr == NULL))
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_OBJ_NULL));
    }
    if ((expectedID != RK_INVALID_KOBJ) &&
        (*(RK_OBJ_ID const *)kobj != expectedID))
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_INVALID_OBJ));
    }
#endif
    RK_OBJ_ID const objID = (expectedID == RK_INVALID_KOBJ) ?
                               *(RK_OBJ_ID const *)kobj : expectedID;
    CHAR const *namePtr = NULL;
    RK_ERR err = RK_ERR_SUCCESS;

    switch (objID)
    {
        case RK_MEMALLOC_KOBJ_ID:
        {
            RK_MEM_PARTITION const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.memPartition.poolPtr = obj->poolPtr;
            infoPtr->data.memPartition.blkSize = obj->blkSize;
            infoPtr->data.memPartition.nMaxBlocks = obj->nMaxBlocks;
            infoPtr->data.memPartition.nFreeBlocks = obj->nFreeBlocks;
            infoPtr->data.memPartition.waitingTasks = obj->waitingQueue.size;
#if (RK_CONF_ASYNCH_MESG == ON)
            infoPtr->data.memPartition.mesgPrioCeiling = obj->mesgPrioCeiling;
            infoPtr->data.memPartition.mesgPrioCeilingEnabled = obj->mesgPrioCeilingEnabled;
#endif
            break;
        }
#if (RK_CONF_SEMAPHORE == ON)
        case RK_SEMAPHORE_KOBJ_ID:
        {
            RK_SEMAPHORE const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.semaphore.value = obj->value;
            infoPtr->data.semaphore.maxValue = obj->maxValue;
            infoPtr->data.semaphore.waitOrder = obj->waitOrder;
            infoPtr->data.semaphore.waitingTasks = obj->waitingQueue.size;
            break;
        }
#endif
#if (RK_CONF_MUTEX == ON)
        case RK_MUTEX_KOBJ_ID:
        {
            RK_MUTEX const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.mutex.lock = obj->lock;
            infoPtr->data.mutex.protocol = obj->protocol;
            infoPtr->data.mutex.mutexPrioCeiling = obj->mutexPrioCeiling;
            infoPtr->data.mutex.ownerPtr = obj->ownerPtr;
            infoPtr->data.mutex.waitingTasks = obj->waitingQueue.size;
            break;
        }
#endif
#if (RK_CONF_SLEEP_QUEUE == ON)
        case RK_SLEEPQ_KOBJ_ID:
        {
            RK_SLEEP_QUEUE const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.sleepQueue.waitingTasks = obj->waitingQueue.size;
            infoPtr->data.sleepQueue.waitOrder = obj->waitOrder;
            infoPtr->data.sleepQueue.lostSignals = obj->lostSignals;
            break;
        }
#endif
#if (RK_CONF_BARRIER == ON)
        case RK_BARRIER_KOBJ_ID:
        {
            RK_BARRIER const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.barrier.parties = obj->parties;
            infoPtr->data.barrier.arrived = obj->arrived;
            infoPtr->data.barrier.generation = obj->generation;
            infoPtr->data.barrier.waitingTasks = obj->waitingQueue.size;
            infoPtr->data.barrier.barrierPrioCeiling = obj->barrierPrioCeiling;
            infoPtr->data.barrier.barrierPrioCeilingEnabled = obj->barrierPrioCeilingEnabled;
            break;
        }
#endif
#if (RK_CONF_MAILBOX == ON)
        case RK_MAILBOX_KOBJ_ID:
        {
            RK_MAILBOX const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.mailbox.owner = obj->owner;
            infoPtr->data.mailbox.bufferPtr = obj->bufferPtr;
            infoPtr->data.mailbox.mesgWords = obj->mesgWords;
            infoPtr->data.mailbox.full = obj->full;
            infoPtr->data.mailbox.nItems = obj->nItems;
            infoPtr->data.mailbox.waitingSenders = obj->waitingSenders.size;
            infoPtr->data.mailbox.waitingReceivers = obj->waitingReceivers.size;
            infoPtr->data.mailbox.sendNotifyCbk = obj->sendNotifyCbk;
            infoPtr->data.mailbox.recvNotifyCbk = obj->recvNotifyCbk;
            break;
        }
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
        case RK_BROADCAST_MESG_KOBJ_ID:
        {
            RK_BROADCAST_MESG const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.broadcastMesg.bufferPtr = obj->bufferPtr;
            infoPtr->data.broadcastMesg.mesgWords = obj->mesgWords;
            infoPtr->data.broadcastMesg.waitingReceivers = kBroadcastMesgCountWaiters(obj);
            infoPtr->data.broadcastMesg.waitingSenders = obj->waitingSenders.size;
            infoPtr->data.broadcastMesg.activeReceivers = obj->activeReceivers;
            infoPtr->data.broadcastMesg.joinedTasks = obj->joinedTasks;
            infoPtr->data.broadcastMesg.waitCalls = obj->waitCalls;
            infoPtr->data.broadcastMesg.prioCeiling = obj->prioCeiling;
            infoPtr->data.broadcastMesg.prioCeilingEnabled = obj->prioCeilingEnabled;
            break;
        }
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
        case RK_MESG_ENDPOINT_KOBJ_ID:
        {
            RK_MESG_ENDPOINT const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.mesgEndpoint.mode = obj->mode;
            infoPtr->data.mesgEndpoint.task = obj->task;
            infoPtr->data.mesgEndpoint.queuedMessages = obj->mesgQueue.size;
            infoPtr->data.mesgEndpoint.ownedMessages = obj->ownedMesgList.size;
            infoPtr->data.mesgEndpoint.waitingReceivers = obj->waitingReceivers.size;
            infoPtr->data.mesgEndpoint.waitSenderPtr = obj->waitSenderPtr;
            infoPtr->data.mesgEndpoint.waitingAllocation = (RK_BOOL)(obj->allocDestPtr != NULL);
            infoPtr->data.mesgEndpoint.waitStatus = obj->waitStatus;
            break;
        }
#endif
#if (RK_CONF_SYNCH_MESG == ON)
        case RK_CHANNEL_KOBJ_ID:
        {
            RK_CHANNEL const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.channel.mode = obj->mode;
            infoPtr->data.channel.state = obj->state;
            infoPtr->data.channel.sender = obj->sender;
            infoPtr->data.channel.receiver = obj->receiver;
            infoPtr->data.channel.receiverWaiting = obj->receiverWaiting;
            infoPtr->data.channel.requestPtr = obj->requestPtr;
            infoPtr->data.channel.requestBytes = obj->requestBytes;
            infoPtr->data.channel.senderStatus = obj->senderStatus;
            if (obj->mode == SYNCH_SEND)
            {
                infoPtr->data.channel.transfer.send.recvPtr = obj->data.send.recvPtr;
                infoPtr->data.channel.transfer.send.capacity = obj->data.send.capacity;
                infoPtr->data.channel.transfer.send.bytesPtr = obj->data.send.bytesPtr;
            }
            else
            {
                infoPtr->data.channel.transfer.invocation.replyPtr = obj->data.invocation.replyPtr;
                infoPtr->data.channel.transfer.invocation.replyCapacity = obj->data.invocation.replyCapacity;
                infoPtr->data.channel.transfer.invocation.replyBytesPtr = obj->data.invocation.replyBytesPtr;
                infoPtr->data.channel.transfer.invocation.callId = obj->data.invocation.callId;
                infoPtr->data.channel.transfer.invocation.acceptedPriority = obj->data.invocation.acceptedPriority;
            }
            break;
        }
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
        case RK_TIMER_KOBJ_ID:
        {
            RK_TIMER const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.timer.active = kTimeoutNodeIsArmed(&obj->timeoutNode);
            infoPtr->data.timer.reload = obj->reload;
            infoPtr->data.timer.phase = obj->phase;
            infoPtr->data.timer.period = obj->period;
            infoPtr->data.timer.nextTime = obj->nextTime;
            infoPtr->data.timer.funPtr = obj->funPtr;
            infoPtr->data.timer.argsPtr = obj->argsPtr;
            break;
        }
#endif
#if (RK_CONF_MRM == ON)
        case RK_MRM_KOBJ_ID:
        {
            RK_MRM const *const obj = kobj;
#if (RK_CONF_ERR_CHECK == ON)
            if (obj->init != RK_TRUE)
            {
                err = RK_ERR_OBJ_NOT_INIT;
                break;
            }
#endif
            namePtr = obj->objName;
            infoPtr->data.mrm.publisherHandle = obj->publisherHandle;
            infoPtr->data.mrm.currBufPtr = obj->currBufPtr;
            infoPtr->data.mrm.size = obj->size;
            infoPtr->data.mrm.nMaxBuffers = obj->mrmMem.nMaxBlocks;
            infoPtr->data.mrm.nFreeBuffers = obj->mrmMem.nFreeBlocks;
            infoPtr->data.mrm.nFreeDataBlocks = obj->mrmDataMem.nFreeBlocks;
            infoPtr->data.mrm.currentUsers = (obj->currBufPtr != NULL) ? obj->currBufPtr->nUsers : 0UL;
            infoPtr->data.mrm.currentReserved = (obj->currBufPtr != NULL) ? obj->currBufPtr->reserved : RK_FALSE;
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
        infoPtr->objPtr = kobj;
        RK_MEMCPY(infoPtr->objName, namePtr, sizeof(infoPtr->objName));
    }
    RK_CR_EXIT
#if (RK_CONF_ERR_CHECK == ON)
    if (err != RK_ERR_SUCCESS)
        return (kQueryFault_(err));
#endif
    return (err);
}

RK_ERR kQuery(VOID const *const kobj, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobj, RK_INVALID_KOBJ, infoPtr));
}

RK_ERR kMemPartitionQuery(RK_MEM_PARTITION const *const kobj,
                          RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobj, RK_MEMALLOC_KOBJ_ID, infoPtr));
}

#if (RK_CONF_SEMAPHORE == ON)
RK_ERR kSemaphoreQuery(RK_SEMAPHORE const *const kobj, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobj, RK_SEMAPHORE_KOBJ_ID, infoPtr));
}
#endif

#if (RK_CONF_MUTEX == ON)
RK_ERR kMutexQuery(RK_MUTEX const *const kobj, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobj, RK_MUTEX_KOBJ_ID, infoPtr));
}
#endif

#if (RK_CONF_SLEEP_QUEUE == ON)
RK_ERR kSleepQueueQuery(RK_SLEEP_QUEUE const *const kobj, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobj, RK_SLEEPQ_KOBJ_ID, infoPtr));
}
#endif

#if (RK_CONF_MAILBOX == ON)
RK_ERR kMailboxQuery(RK_MAILBOX const *const kobj, RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobj, RK_MAILBOX_KOBJ_ID, infoPtr));
}
#endif

#if (RK_CONF_BROADCAST_MESG == ON)
RK_ERR kBroadcastMesgQuery(RK_BROADCAST_MESG const *const kobj,
                           RK_QUERY_INFO *const infoPtr)
{
    return (kQuery_(kobj, RK_BROADCAST_MESG_KOBJ_ID, infoPtr));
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
    RK_TCB const *const task = (taskHandle != NULL) ? taskHandle : RK_gRunPtr;
#if (RK_CONF_ERR_CHECK == ON)
    if (task == NULL)
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_OBJ_NULL));
    }
    if (task->init != RK_TRUE)
    {
        RK_CR_EXIT
        return (kQueryFault_(RK_ERR_OBJ_NOT_INIT));
    }
#endif
    infoPtr->objID = RK_TASKHANDLE_KOBJ_ID;
    infoPtr->objPtr = task;
    RK_MEMCPY(infoPtr->objName, task->taskName, sizeof(infoPtr->objName));
    infoPtr->data.task.tid = task->tid;
    infoPtr->data.task.status = task->status;
    infoPtr->data.task.priority = task->priority;
    infoPtr->data.task.prioNominal = task->prioNominal;
    infoPtr->data.task.runCnt = task->runCnt;
    infoPtr->data.task.lostSignals = task->lostSignals;
    infoPtr->data.task.preempt = task->preempt;
    infoPtr->data.task.schLock = task->schLock;
    infoPtr->data.task.stackSize = task->stackSize;
    infoPtr->data.task.timeOut = task->timeOut;
    infoPtr->data.task.flagsCurr = task->flagsCurr;
    infoPtr->data.task.flagsReq = task->flagsReq;
    infoPtr->data.task.flagsOpt = task->flagsOpt;
#if (RK_CONF_SLEEP_RELEASE == ON)
    infoPtr->data.task.wakeTime = task->wakeTime;
#endif
#if ((RK_CONF_SLEEP_RELEASE == ON) || (RK_CONF_SLEEP_UNTIL == ON))
    infoPtr->data.task.overrunCount = task->overrunCount;
#endif
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
