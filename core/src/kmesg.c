/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V1.0.0   | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* COMPONENT: ASYNCHRONOUS MESSAGE ENDPOINT                                   */
/******************************************************************************/
/**
 * @details
 * Asynchronous messages are pass-by-reference buffers from RK_MESG pools.
 * Each participating task attaches an application-provided RK_MESG_ENDPOINT.
 *
 * Ceiling protocol:
 * - kMesgPoolInit() may attach a priority ceiling to a message pool.
 * - RK_MESG_PRIO_CEILING_NONE disables the protocol for that pool.
 * - A task whose effective priority is already higher than the configured
 *   ceiling cannot acquire ownership of a message from that pool.
 * - While an admitted task owns at least one message from a ceiling-enabled
 *   pool, or waits to allocate a message from that pool, the scheduler raises
 *   that task's effective priority to at least the pool ceiling.
 * - Ownership is tracked by each endpoint's ownedMesgList. kMesgSetOwner_()
 *   is the transfer point that updates this list and triggers effective
 *   priority recomputation for the old and new owners.
 * - Ownership starts when a task allocates a message, transfers to the receiver
 *   at send time, stays with the receiver while queued/received, and ends when
 *   the message is freed or handed directly to a blocked allocator.
 * - ISR callers may allocate with RK_NO_WAIT only from ceiling-disabled pools.
 */



#define RK_SOURCE_CODE

#include <kmesg.h>
#include <kmem.h>
#include <ksch.h>
#include <ktimer.h>
#include <ktrace.h>
#include <kerr.h>

#if (RK_CONF_ASYNCH_MESG == ON)


#ifndef K_GET_MESG_ADDR
#define K_GET_MESG_ADDR(nodePtr) K_GET_CONTAINER_ADDR(nodePtr, RK_MESG, mesgNode)
#endif

/* mothers lil helper */

/* Compute the word-aligned storage size of a message header and payload,
 * checking for overflow. */
static inline ULONG kMesgBlockBytes_(ULONG const payloadBytes)
{
    if ((payloadBytes == 0UL) ||
        (payloadBytes > (RK_ULONG_MAX - sizeof(RK_MESG))))
    {
        return (0UL);
    }

    ULONG const mesgBytes = sizeof(RK_MESG) + payloadBytes;

    if (mesgBytes > (RK_ULONG_MAX - (RK_WORD_SIZE - 1UL)))
    {
        return (0UL);
    }

    return ((mesgBytes + RK_WORD_SIZE - 1UL) &
            ~(RK_WORD_SIZE - 1UL));
}
/* Check that a message pointer has the message object identifier. */
RK_FORCE_INLINE
static inline RK_BOOL kMesgIsValid_(RK_MESG const *const mesgPtr)
{
    return (((mesgPtr != NULL) && (mesgPtr->objID == RK_MESG_KOBJ_ID))
                ? RK_TRUE
                : RK_FALSE);
}

/* Verify that the task has an initialised message endpoint bound to it. */
static inline RK_BOOL kMesgTaskHasEndpoint_(RK_TCB const *const taskPtr)
{
    if ((taskPtr == NULL) || (taskPtr->mesgEndpointPtr == NULL))
    {
        return (RK_FALSE);
    }

    RK_MESG_ENDPOINT const *const endpointPtr = taskPtr->mesgEndpointPtr;
    return ((endpointPtr->objID == RK_MESG_ENDPOINT_KOBJ_ID) &&
            (endpointPtr->init == RK_TRUE) && (endpointPtr->task == taskPtr));
}

/* Check whether a task's bound endpoint supports receiving. */
static inline RK_BOOL kMesgTaskCanReceive_(RK_TCB const *const taskPtr)
{
    return ((kMesgTaskHasEndpoint_(taskPtr) == RK_TRUE) &&
            (taskPtr->mesgEndpointPtr->mode == RK_MESG_SEND_RECV));
}


/* Identify states in which the application owns an allocated or received
 * message. */
RK_FORCE_INLINE
static inline RK_BOOL kMesgStateOwned_(RK_MESG const *const mesgPtr)
{
    return (((mesgPtr->state == RK_MESG_STATE_ALLOCATED) ||
             (mesgPtr->state == RK_MESG_STATE_RECEIVED))
                ? RK_TRUE
                : RK_FALSE);
}
/* Identify states in which a message retains a sender identity. */
RK_FORCE_INLINE
static inline RK_BOOL kMesgStateHasSender_(RK_MESG const *const mesgPtr)
{
    return (((mesgPtr->state == RK_MESG_STATE_QUEUED) ||
             (mesgPtr->state == RK_MESG_STATE_RECEIVED))
                ? RK_TRUE
                : RK_FALSE);
}

/* Map internal scheduler results to the public result of completing a
 * message operation. */
RK_FORCE_INLINE
static inline RK_ERR kMesgPublicReadyErr_(RK_ERR const err)
{
    if ((err == RK_ERR_RESCHED_PENDING) ||
        (err == RK_ERR_RESCHED_NOT_NEEDED))
    {
        return (RK_ERR_SUCCESS);
    }

    return (err);
}

/* Clear the endpoint's receive filter, destination, and wait result. */
RK_FORCE_INLINE
static inline VOID kMesgClearWait_(RK_TCB *const taskPtr)
{
    taskPtr->mesgEndpointPtr->waitSenderPtr = NULL;
    taskPtr->mesgEndpointPtr->waitDestPtr = NULL;
    taskPtr->mesgEndpointPtr->waitStatus = RK_ERR_SUCCESS;
}

/* Clear the endpoint's saved output pointer for a blocked allocation. */
RK_FORCE_INLINE
static inline VOID kMesgClearAllocWait_(RK_TCB *const taskPtr)
{
    taskPtr->mesgEndpointPtr->allocDestPtr = NULL;
}

/* Check whether the task's effective priority is admissible under the pool's
 * ceiling. */
RK_FORCE_INLINE
static inline RK_BOOL kMesgPoolCeilingAdmits_(RK_MEM_PARTITION const *const poolPtr,
                                              RK_TCB const *const taskPtr)
{
    if ((taskPtr == NULL) || (poolPtr->mesgPrioCeilingEnabled != RK_TRUE))
    {
        return (RK_TRUE);
    }

    return ((taskPtr->priority < poolPtr->mesgPrioCeiling) ? RK_FALSE
                                                           : RK_TRUE);
}


/*
 * Ownership is the priority-ceiling hook. This is the only helper that moves a
 * message in or out of a task's owned-message list, and that list is what the
 * scheduler scans when recomputing effective priority.
 */
static VOID kMesgSetOwner_(RK_MESG *const mesgPtr,
                           RK_TASK_HANDLE const ownerPtr)
{
    RK_TASK_HANDLE const oldOwnerPtr = mesgPtr->owner;

    if (oldOwnerPtr == ownerPtr)
    {
        return;
    }

    if (oldOwnerPtr != NULL)
    {
        RK_ERR const err =
            kListRemove(&oldOwnerPtr->mesgEndpointPtr->ownedMesgList,
                        &mesgPtr->ownerNode);
        K_ASSERT(err == RK_ERR_SUCCESS);
    }

    mesgPtr->owner = ownerPtr;
    mesgPtr->ownerNode.nextPtr = NULL;
    mesgPtr->ownerNode.prevPtr = NULL;

    if (ownerPtr != NULL)
    {
        RK_ERR const err =
            kListAddTail(&ownerPtr->mesgEndpointPtr->ownedMesgList,
                         &mesgPtr->ownerNode);
        K_ASSERT(err == RK_ERR_SUCCESS);
    }

    if (oldOwnerPtr != NULL)
    {
        /* Removing the message may drop the old owner's ceiling boost. */
        kTaskUpdateEffectivePrioChain(oldOwnerPtr);
    }

    if (ownerPtr != NULL)
    {
        /* Adding the message may apply the new owner's ceiling boost. */
        kTaskUpdateEffectivePrioChain(ownerPtr);
    }
}

/*
 * Allocated buffers are immediately owned by the allocator, so the pool
 * ceiling protects the whole fill/send window.
 */
static inline VOID kMesgInitAllocatedBuf_(RK_MESG *const mesgPtr,
                                          RK_MEM_PARTITION *const poolPtr,
                                          RK_TASK_HANDLE const ownerPtr)
{
    if (mesgPtr->objID != RK_MESG_KOBJ_ID)
    {
        mesgPtr->ownerNode.nextPtr = NULL;
        mesgPtr->ownerNode.prevPtr = NULL;
        mesgPtr->owner = NULL;
    }

    mesgPtr->mesgNode.nextPtr = NULL;
    mesgPtr->mesgNode.prevPtr = NULL;
    mesgPtr->poolPtr = poolPtr;
    mesgPtr->sender = NULL;
    mesgPtr->receiver = NULL;
    mesgPtr->payloadBytes = poolPtr->mesgPayloadBytes;
    mesgPtr->senderPid = 0U;
    mesgPtr->receiverPid = 0U;
    mesgPtr->state = RK_MESG_STATE_ALLOCATED;
    mesgPtr->objID = RK_MESG_KOBJ_ID;
    kMesgSetOwner_(mesgPtr, ownerPtr);
}

/* Take a block from the message partition and assign initial ownership to
 * the calling task when in task context. */
static RK_ERR kMesgAllocFromPool_(RK_MEM_PARTITION *const poolPtr,
                                  RK_MESG **const mesgPPtr)
{
    RK_MESG *const mesgPtr = (RK_MESG *)kMemPartitionAlloc(poolPtr);
    if (mesgPtr == NULL)
    {
        return (RK_ERR_BUFFER_EMPTY);
    }

    kMesgInitAllocatedBuf_(mesgPtr, poolPtr,
                           (kIsISR() != RK_FALSE) ? NULL : RK_gRunPtr);
    *mesgPPtr = mesgPtr;
    return (RK_ERR_SUCCESS);
}

/*
 * A freed message can satisfy a blocked kMesgAlloc() caller directly. Reuse
 * the buffer for the highest-priority waiting allocator instead of returning it
 * to the partition free list first; kMesgInitAllocatedBuf_() transfers the
 * ceiling ownership to that allocator.
 */
static RK_ERR kMesgHandoffToWaitingAllocator_(RK_MEM_PARTITION *const poolPtr,
                                              RK_MESG *const mesgPtr,
                                              RK_TCB *const allocatorPtr)
{
    RK_ERR err = kWaitQRemove(&poolPtr->waitingQueue, allocatorPtr);
    K_ASSERT(err == RK_ERR_SUCCESS);
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

    if (allocatorPtr->timeoutNode.timeoutType == RK_TIMEOUT_BLOCKING)
    {
        kRemoveTimeoutNode(&allocatorPtr->timeoutNode);
        allocatorPtr->timeoutNode.timeoutType = 0U;
    }

    K_ASSERT(allocatorPtr->mesgEndpointPtr->allocDestPtr != NULL);
    if (allocatorPtr->mesgEndpointPtr->allocDestPtr == NULL)
    {
        return (RK_ERR_OBJ_NULL);
    }

    kMesgInitAllocatedBuf_(mesgPtr, poolPtr, allocatorPtr);
    *(allocatorPtr->mesgEndpointPtr->allocDestPtr) = mesgPtr;
    kMesgClearAllocWait_(allocatorPtr);

    err = kMesgPublicReadyErr_(kReadySwtch(allocatorPtr));
    kTraceRecordObject(poolPtr, RK_TRACE_OP_WAKE, err,
                       poolPtr->waitingQueue.size);
    return (err);
}

/* Match the receive filter against the stored sender handle and PID, or
 * accept any sender. */
static inline RK_BOOL kMesgSenderMatches_(RK_MESG const *const mesgPtr,
                                          RK_TASK_HANDLE const fromTaskHandle)
{
    if (fromTaskHandle == RK_ANY_TASK)
    {
        return (RK_TRUE);
    }

    return (((mesgPtr->sender == fromTaskHandle) &&
             (mesgPtr->senderPid == fromTaskHandle->tid))
                ? RK_TRUE
                : RK_FALSE);
}

/* Validate a receive filter that names a task or accepts any sender. */
static RK_ERR kMesgValidateFilter_(RK_TASK_HANDLE const fromTaskHandle)
{
    if (fromTaskHandle == RK_ANY_TASK)
    {
        return (RK_ERR_SUCCESS);
    }

    if (fromTaskHandle == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    if (fromTaskHandle->init != RK_TRUE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
#endif
        return (RK_ERR_OBJ_NOT_INIT);
    }

    return (RK_ERR_SUCCESS);
}

/* Remove the first matching message from the receiver's queue and mark it
 * as received. The caller holds the critical section. */
static RK_MESG *kMesgDequeueMatching_(RK_TCB *const receiverPtr,
                                      RK_TASK_HANDLE const fromTaskHandle)
{
    RK_NODE *nodePtr = receiverPtr->mesgEndpointPtr->mesgQueue.listDummy.nextPtr;

    while (nodePtr != &receiverPtr->mesgEndpointPtr->mesgQueue.listDummy)
    {
        RK_NODE *const nextPtr = nodePtr->nextPtr;
        RK_MESG *const mesgPtr = K_GET_MESG_ADDR(nodePtr);

        if (kMesgSenderMatches_(mesgPtr, fromTaskHandle) == RK_TRUE)
        {
            RK_ERR const err =
                kListRemove(&receiverPtr->mesgEndpointPtr->mesgQueue, nodePtr);
            K_ASSERT(err == RK_ERR_SUCCESS);
            /*
             * No owner change here: send-time ownership already put this
             * message on the receiver's owned list for ceiling accounting.
             */
            mesgPtr->state = RK_MESG_STATE_RECEIVED;
            mesgPtr->receiver = receiverPtr;
            mesgPtr->receiverPid = receiverPtr->tid;
            return (mesgPtr);
        }

        nodePtr = nextPtr;
        RK_COMPILER_BARRIER
    }

    return (NULL);
}

/* Check whether an endpoint has a receive destination whose sender filter
 * matches the message. */
static RK_BOOL kMesgReceiverWaitMatches_(RK_TCB const *const receiverPtr,
                                         RK_MESG const *const mesgPtr)
{
    if ((receiverPtr == NULL) || (receiverPtr->mesgEndpointPtr == NULL) ||
        (receiverPtr->mesgEndpointPtr->waitDestPtr == NULL))
    {
        return (RK_FALSE);
    }

    return (kMesgSenderMatches_(mesgPtr,
                                receiverPtr->mesgEndpointPtr->waitSenderPtr));
}

/* Disarm an armed blocking deadline before a message delivery satisfies the
 * wait. */
static RK_ERR kMesgDisarmBlockingTimeout_(RK_TCB *const taskPtr)
{
    if (taskPtr->timeoutNode.timeoutType != RK_TIMEOUT_BLOCKING)
    {
        return (RK_ERR_SUCCESS);
    }

    return (kTimeoutNodeDisarm(&taskPtr->timeoutNode));
}

/* Deliver a matching message directly to a receiver whose wait is still
 * eligible and make the receiver ready. */
static RK_BOOL kMesgDeliverToWaiter_(RK_TCB *const receiverPtr,
                                     RK_MESG *const mesgPtr,
                                     RK_ERR *const errPtr)
{
    if ((receiverPtr->mesgEndpointPtr->waitingReceivers.size == 0UL) ||
        (kTimeoutNodeExpired(&receiverPtr->timeoutNode) == RK_TRUE) ||
        (kMesgReceiverWaitMatches_(receiverPtr, mesgPtr) == RK_FALSE))
    {
        return (RK_FALSE);
    }

    RK_TCB *waiterPtr = kTCBQPeek(&receiverPtr->mesgEndpointPtr->waitingReceivers);
    K_ASSERT(waiterPtr == receiverPtr);
    RK_ERR err = kWaitQDeq(&receiverPtr->mesgEndpointPtr->waitingReceivers, &waiterPtr);
    K_ASSERT(err == RK_ERR_SUCCESS);
    if (err != RK_ERR_SUCCESS)
    {
        *errPtr = err;
        return (RK_TRUE);
    }

    err = kMesgDisarmBlockingTimeout_(receiverPtr);
    K_ASSERT(err == RK_ERR_SUCCESS);
    if (err != RK_ERR_SUCCESS)
    {
        *errPtr = err;
        return (RK_TRUE);
    }

    /*
     * Send-time ownership already moved the message to the receiver; direct
     * delivery only completes the wait.
     */
    mesgPtr->state = RK_MESG_STATE_RECEIVED;
    mesgPtr->receiver = receiverPtr;
    mesgPtr->receiverPid = receiverPtr->tid;
    *(receiverPtr->mesgEndpointPtr->waitDestPtr) = mesgPtr;
    receiverPtr->mesgEndpointPtr->waitStatus = RK_ERR_SUCCESS;
    kMesgClearWait_(receiverPtr);

    *errPtr = kMesgPublicReadyErr_(kReadySwtch(receiverPtr));
    kTraceRecordObject(receiverPtr->mesgEndpointPtr, RK_TRACE_OP_WAKE,
                       *errPtr, receiverPtr->mesgEndpointPtr->mesgQueue.size);
    return (RK_TRUE);
}

RK_ERR kMesgEndpointInit(RK_MESG_ENDPOINT *const kobj,
                        RK_TASK_HANDLE const taskHandle,
                        RK_OPTION const mode)
{
    RK_CR_AREA
    RK_CR_ENTER

    if ((kobj == NULL) || (taskHandle == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if ((taskHandle == RK_ANY_TASK) ||
        ((mode != RK_MESG_SEND_ONLY) && (mode != RK_MESG_SEND_RECV)))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    if (taskHandle->init != RK_TRUE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if (kIsISR())
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if ((kobj->init == RK_TRUE) || (taskHandle->mesgEndpointPtr != NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_DOUBLE_INIT);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_DOUBLE_INIT);
    }

#if (RK_CONF_SYNCH_MESG == ON)
    if (mode == RK_MESG_SEND_RECV)
    {
        RK_NODE const *nodePtr = taskHandle->channelList.listDummy.nextPtr;
        while (nodePtr != &taskHandle->channelList.listDummy)
        {
            RK_CHANNEL const *const channelPtr =
                K_GET_CONTAINER_ADDR(nodePtr, RK_CHANNEL_BINDING, node)->channelPtr;
            if (channelPtr->receiver == taskHandle)
            {
#if (RK_CONF_ERR_CHECK == ON)
                K_ERR_HANDLER(RK_FAULT_HAS_OWNER);
#endif
                RK_CR_EXIT
                return (RK_ERR_HAS_OWNER);
            }
            nodePtr = nodePtr->nextPtr;
        }
    }
#endif

    kobj->objID = RK_MESG_ENDPOINT_KOBJ_ID;
    kobj->objName[0] = '\0';
    kobj->init = RK_TRUE;
    kobj->mode = mode;
    kobj->task = taskHandle;
    kListInit(&kobj->mesgQueue);
    kListInit(&kobj->waitingReceivers);
    kListInit(&kobj->ownedMesgList);
    kobj->allocDestPtr = NULL;
    taskHandle->mesgEndpointPtr = kobj;
    kMesgClearWait_(taskHandle);
    kTraceRegisterObject(kobj, RK_MESG_ENDPOINT_KOBJ_ID);

    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

RK_ERR kMesgEndpointDestroy(RK_MESG_ENDPOINT *const kobj)
{
    RK_CR_AREA
    RK_CR_ENTER

    if (kIsISR())
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }
    if (kobj == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }
    if (kobj->init != RK_TRUE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }
    if ((kobj->objID != RK_MESG_ENDPOINT_KOBJ_ID) ||
        (kobj->task == NULL) || (kobj->task->mesgEndpointPtr != kobj))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }
    if ((kobj->mesgQueue.size != 0UL) ||
        (kobj->waitingReceivers.size != 0UL) ||
        (kobj->ownedMesgList.size != 0UL) ||
        (kobj->waitSenderPtr != NULL) || (kobj->waitDestPtr != NULL) ||
        (kobj->allocDestPtr != NULL))
    {
        RK_CR_EXIT
        return (RK_ERR_HAS_OWNER);
    }

    kTraceUnregisterObject(kobj);
    kobj->task->mesgEndpointPtr = NULL;
    kobj->task = NULL;
    kobj->init = RK_FALSE;
    kobj->objID = RK_INVALID_KOBJ;
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

RK_ERR kMesgPoolInit(RK_MEM_PARTITION *const poolPtr,
                     VOID *const memPoolPtr,
                     ULONG const payloadBytes,
                     ULONG const nMesg,
                     RK_PRIO const ceilingPrio)
{
    ULONG const blockBytes = kMesgBlockBytes_(payloadBytes);

    if (blockBytes == 0UL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
#endif
        return (RK_ERR_INVALID_PARAM);
    }

    if ((ceilingPrio != RK_MESG_PRIO_CEILING_NONE) &&
        (ceilingPrio > RK_CONF_MIN_PRIO))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_TASK_INVALID_PRIO);
#endif
        return (RK_ERR_INVALID_PRIO);
    }

    RK_ERR const err = kMemPartitionInit(poolPtr, memPoolPtr, blockBytes,
                                         nMesg);
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

    poolPtr->mesgPayloadBytes = payloadBytes;

    /*
     * kMemPartitionInit() leaves the generic partition ceiling-disabled.
     * Message pools opt in here when the caller supplied a real ceiling.
     */
    if (ceilingPrio == RK_MESG_PRIO_CEILING_NONE)
    {
        poolPtr->mesgPrioCeiling = RK_MESG_PRIO_CEILING_NONE;
        poolPtr->mesgPrioCeilingEnabled = RK_FALSE;
    }
    else
    {
        poolPtr->mesgPrioCeiling = ceilingPrio;
        poolPtr->mesgPrioCeilingEnabled = RK_TRUE;
    }

    return (RK_ERR_SUCCESS);
}

RK_ERR kMesgAlloc(RK_MEM_PARTITION *const poolPtr,
                  RK_MESG **const mesgPPtr,
                  RK_TICK const timeout)
{
    RK_CR_AREA
    RK_CR_ENTER

    RK_TICK const deadline = K_TICK_ADD(kTickGet(), timeout);

#if (RK_CONF_ERR_CHECK == ON)
    if ((poolPtr == NULL) || (mesgPPtr == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (poolPtr->objID != RK_MEMALLOC_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (poolPtr->init != RK_TRUE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if (K_BLOCKING_ON_ISR(timeout))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if ((kIsISR() != RK_FALSE) &&
        (poolPtr->mesgPrioCeilingEnabled == RK_TRUE))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if ((timeout != RK_WAIT_FOREVER) && (timeout > RK_MAX_PERIOD))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_TIMEOUT);
        RK_CR_EXIT
        return (RK_ERR_INVALID_TIMEOUT);
    }

    if ((kIsISR() == RK_FALSE) &&
        (kMesgPoolCeilingAdmits_(poolPtr, RK_gRunPtr) == RK_FALSE))
    {
        K_ERR_HANDLER(RK_FAULT_TASK_INVALID_PRIO);
        RK_CR_EXIT
        return (RK_ERR_INVALID_PRIO);
    }
#endif

    *mesgPPtr = NULL;

    /* A plain partition does not establish the header and payload types. */
    if (poolPtr->mesgPayloadBytes == 0UL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_MEM_SIZE);
#endif
        RK_CR_EXIT
        return (RK_ERR_MEM_SIZE);
    }

    if ((kIsISR() != RK_FALSE) &&
        (poolPtr->mesgPrioCeilingEnabled == RK_TRUE))
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if ((RK_gRunPtr == NULL) && (timeout != RK_NO_WAIT))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if ((kIsISR() == RK_FALSE) && (RK_gRunPtr != NULL) &&
        (kMesgTaskHasEndpoint_(RK_gRunPtr) == RK_FALSE))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    RK_ERR err = kMesgAllocFromPool_(poolPtr, mesgPPtr);
    if (err == RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (RK_ERR_SUCCESS);
    }
    if ((err != RK_ERR_BUFFER_EMPTY) || (timeout == RK_NO_WAIT))
    {
        RK_CR_EXIT
        return (err);
    }

    while (*mesgPPtr == NULL)
    {
        if (timeout != RK_WAIT_FOREVER)
        {
            RK_gRunPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
            RK_ERR const timeoutErr =
                kTimeoutNodeAddUntil(&RK_gRunPtr->timeoutNode, timeout,
                                     deadline);
            if (timeoutErr != RK_ERR_SUCCESS)
            {
                kTimeoutNodeReset(&RK_gRunPtr->timeoutNode);
                if (timeoutErr == RK_ERR_TIMEOUT)
                {
                    kMesgClearAllocWait_(RK_gRunPtr);
                    kTraceRecordObject(poolPtr,
                                       RK_TRACE_OP_TIMEOUT, timeoutErr,
                                       poolPtr->waitingQueue.size);
                }
                RK_CR_EXIT
                return (timeoutErr);
            }
        }

        RK_TASK_STATUS_CHANGE(RK_WAITING_ALLOC);
        RK_gRunPtr->mesgEndpointPtr->allocDestPtr = mesgPPtr;
        kTraceRecordObject(poolPtr, RK_TRACE_OP_WAIT_BLOCK, RK_ERR_SUCCESS,
                           poolPtr->waitingQueue.size + 1UL);
        err = kWaitQEnqByPrio(&poolPtr->waitingQueue, RK_gRunPtr);
        K_ASSERT(err == RK_ERR_SUCCESS);
        if (err != RK_ERR_SUCCESS)
        {
            if (timeout != RK_WAIT_FOREVER)
            {
                RK_ERR const disarmErr =
                    kTimeoutNodeDisarm(&RK_gRunPtr->timeoutNode);
                K_ASSERT(disarmErr == RK_ERR_SUCCESS);
            }
            kMesgClearAllocWait_(RK_gRunPtr);
            RK_gRunPtr->status = RK_RUNNING;
            RK_CR_EXIT
            return (err);
        }
        kTaskUpdateEffectivePrioChain(RK_gRunPtr);

        kPendCtxSwtch();
        RK_CR_EXIT
        RK_CR_ENTER

        if (RK_gRunPtr->timeOut)
        {
            RK_gRunPtr->timeOut = RK_FALSE;
            kMesgClearAllocWait_(RK_gRunPtr);
            kTraceRecordObject(poolPtr, RK_TRACE_OP_TIMEOUT, RK_ERR_TIMEOUT,
                               poolPtr->waitingQueue.size);
            RK_CR_EXIT
            return (RK_ERR_TIMEOUT);
        }

        if (*mesgPPtr != NULL)
        {
            kTraceRecordObject(poolPtr, RK_TRACE_OP_ALLOC, RK_ERR_SUCCESS,
                               poolPtr->nFreeBlocks);
            RK_CR_EXIT
            return (RK_ERR_SUCCESS);
        }

        err = kMesgAllocFromPool_(poolPtr, mesgPPtr);
        if (err == RK_ERR_SUCCESS)
        {
            RK_CR_EXIT
            return (RK_ERR_SUCCESS);
        }
        if (err != RK_ERR_BUFFER_EMPTY)
        {
            RK_CR_EXIT
            return (err);
        }
    }

    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

RK_ERR kMesgFree(RK_MESG *const mesgPtr)
{
    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)
    if (mesgPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (mesgPtr->objID != RK_MESG_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }
#endif

    if (mesgPtr == NULL)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (kMesgIsValid_(mesgPtr) == RK_FALSE)
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (kMesgStateOwned_(mesgPtr) == RK_FALSE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_MESG_INVALID_STATE);
#endif
        RK_CR_EXIT
        return (RK_ERR_MESG_INVALID_STATE);
    }

    RK_MEM_PARTITION *const poolPtr = mesgPtr->poolPtr;
    if (poolPtr == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    RK_TCB *const allocatorPtr = kWaitQPeek(&poolPtr->waitingQueue);
    if (allocatorPtr != NULL)
    {
        /*
         * A waiting allocator takes ownership immediately, so the ceiling moves
         * directly from the freeing task to that allocator.
         */
        RK_ERR const err = kMesgHandoffToWaitingAllocator_(poolPtr, mesgPtr,
                                                         allocatorPtr);
        RK_CR_EXIT
        return (err);
    }

    /*
     * No allocator is waiting. Clear ownership before returning the buffer to
     * the pool so the freeing task loses this pool's ceiling contribution.
     */
    kMesgSetOwner_(mesgPtr, NULL);
    mesgPtr->sender = NULL;
    mesgPtr->receiver = NULL;
    mesgPtr->senderPid = 0U;
    mesgPtr->receiverPid = 0U;
    mesgPtr->state = RK_MESG_STATE_FREE;
    mesgPtr->objID = RK_INVALID_KOBJ;
    RK_ERR const err = kMemPartitionFree(poolPtr, mesgPtr);
    K_ASSERT(err == RK_ERR_SUCCESS);
    RK_CR_EXIT
    return (err);
}

/* Locate the member through the complete backing array. The header alone
 * ends at the payload address and cannot supply its storage extent. */
static inline BYTE *kMesgPayloadAddress_(RK_MESG const *const mesgPtr)
{
    if (kMesgIsValid_(mesgPtr) == RK_FALSE)
    {
        return (NULL);
    }

    RK_MEM_PARTITION const *const poolPtr = mesgPtr->poolPtr;
    UINTPTR const offset = (UINTPTR)mesgPtr - (UINTPTR)poolPtr->poolPtr;
    return (poolPtr->poolPtr + offset + sizeof(RK_MESG));
}

VOID *kMesgPayload(RK_MESG *const mesgPtr)
{
    return (kMesgPayloadAddress_(mesgPtr));
}

VOID const *kMesgPayloadConst(RK_MESG const *const mesgPtr)
{
    return (kMesgPayloadAddress_(mesgPtr));
}

ULONG kMesgPayloadBytes(RK_MESG const *const mesgPtr)
{
    if (kMesgIsValid_(mesgPtr) == RK_FALSE)
    {
        return (0UL);
    }

    return (mesgPtr->payloadBytes);
}

RK_TASK_HANDLE kMesgGetSenderHandle(RK_MESG const *const mesgPtr)
{
    if (kMesgIsValid_(mesgPtr) == RK_FALSE)
    {
        return (NULL);
    }

    return (mesgPtr->sender);
}

RK_ERR kMesgGetSenderID(RK_MESG const *const mesgPtr,
                        RK_TID *const senderIDPtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((mesgPtr == NULL) || (senderIDPtr == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        return (RK_ERR_OBJ_NULL);
    }

    if (mesgPtr->objID != RK_MESG_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        return (RK_ERR_INVALID_OBJ);
    }
#endif

    if ((mesgPtr == NULL) || (senderIDPtr == NULL))
    {
        return (RK_ERR_OBJ_NULL);
    }

    if (kMesgIsValid_(mesgPtr) == RK_FALSE)
    {
        return (RK_ERR_INVALID_OBJ);
    }

    if (kMesgStateHasSender_(mesgPtr) == RK_FALSE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_MESG_INVALID_STATE);
#endif
        return (RK_ERR_MESG_INVALID_STATE);
    }

    *senderIDPtr = mesgPtr->senderPid;
    return (RK_ERR_SUCCESS);
}

RK_ERR kMesgSend(RK_TASK_HANDLE const taskHandle,
                 RK_MESG *const mesgPtr)
{
    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)
    if ((taskHandle == NULL) || (mesgPtr == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (taskHandle == RK_ANY_TASK)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    if (taskHandle->init != RK_TRUE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if (kIsISR())
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }
#endif

    if ((taskHandle == NULL) || (mesgPtr == NULL))
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (taskHandle == RK_ANY_TASK)
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    if ((kIsISR()) || (RK_gRunPtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if (taskHandle->init != RK_TRUE)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if (kMesgTaskCanReceive_(taskHandle) == RK_FALSE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if (kMesgIsValid_(mesgPtr) == RK_FALSE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (kMesgStateOwned_(mesgPtr) == RK_FALSE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_MESG_INVALID_STATE);
#endif
        RK_CR_EXIT
        return (RK_ERR_MESG_INVALID_STATE);
    }

    if (kMesgPoolCeilingAdmits_(mesgPtr->poolPtr, taskHandle) == RK_FALSE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_TASK_INVALID_PRIO);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_PRIO);
    }

    mesgPtr->sender = RK_gRunPtr;
    mesgPtr->senderPid = RK_gRunPtr->tid;
    mesgPtr->receiver = taskHandle;
    mesgPtr->receiverPid = taskHandle->tid;
    /*
     * The sender gives up ceiling ownership at send time. The receiver owns the
     * message while it is queued and while it processes the received buffer.
     */
    kMesgSetOwner_(mesgPtr, taskHandle);

    RK_ERR err = RK_ERR_SUCCESS;
    if (kMesgDeliverToWaiter_(taskHandle, mesgPtr, &err) == RK_TRUE)
    {
        kTraceRecordObject(mesgPtr->poolPtr, RK_TRACE_OP_SEND, err,
                           taskHandle->mesgEndpointPtr->mesgQueue.size);
        kTraceRecordObject(taskHandle->mesgEndpointPtr, RK_TRACE_OP_SEND, err,
                           taskHandle->mesgEndpointPtr->mesgQueue.size);
        RK_CR_EXIT
        return (err);
    }

    mesgPtr->state = RK_MESG_STATE_QUEUED;
    err = kListAddTail(&taskHandle->mesgEndpointPtr->mesgQueue, &mesgPtr->mesgNode);
    kTraceRecordObject(mesgPtr->poolPtr, RK_TRACE_OP_SEND, err,
                       taskHandle->mesgEndpointPtr->mesgQueue.size);
    kTraceRecordObject(taskHandle->mesgEndpointPtr, RK_TRACE_OP_SEND, err,
                       taskHandle->mesgEndpointPtr->mesgQueue.size);

    RK_CR_EXIT
    return (err);
}

RK_ERR kMesgWait(RK_TASK_HANDLE const fromTaskHandle,
                 RK_MESG **const mesgPPtr,
                 RK_TICK const timeout)
{
    RK_CR_AREA
    RK_CR_ENTER

    RK_TICK const deadline = K_TICK_ADD(kTickGet(), timeout);

#if (RK_CONF_ERR_CHECK == ON)
    if (mesgPPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if ((kIsISR()) || (RK_gRunPtr == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if (kMesgTaskCanReceive_(RK_gRunPtr) == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if ((timeout != RK_WAIT_FOREVER) && (timeout > RK_MAX_PERIOD))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_TIMEOUT);
        RK_CR_EXIT
        return (RK_ERR_INVALID_TIMEOUT);
    }
#endif

    if (mesgPPtr == NULL)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if ((kIsISR()) || (RK_gRunPtr == NULL))
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    *mesgPPtr = NULL;

    RK_ERR err = kMesgValidateFilter_(fromTaskHandle);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }

    if (kMesgTaskCanReceive_(RK_gRunPtr) == RK_FALSE)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if ((timeout != RK_WAIT_FOREVER) && (timeout > RK_MAX_PERIOD))
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_TIMEOUT);
    }

    while (*mesgPPtr == NULL)
    {
        *mesgPPtr = kMesgDequeueMatching_(RK_gRunPtr, fromTaskHandle);
        if (*mesgPPtr != NULL)
        {
            kTraceRecordObject((*mesgPPtr)->poolPtr, RK_TRACE_OP_RECV,
                               RK_ERR_SUCCESS,
                               RK_gRunPtr->mesgEndpointPtr->mesgQueue.size);
            kTraceRecordObject(RK_gRunPtr->mesgEndpointPtr, RK_TRACE_OP_RECV,
                               RK_ERR_SUCCESS,
                               RK_gRunPtr->mesgEndpointPtr->mesgQueue.size);
            RK_CR_EXIT
            return (RK_ERR_SUCCESS);
        }

        if (timeout == RK_NO_WAIT)
        {
            RK_CR_EXIT
            return (RK_ERR_BUFFER_EMPTY);
        }

        if (timeout != RK_WAIT_FOREVER)
        {
            RK_gRunPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
            RK_ERR const timeoutErr =
                kTimeoutNodeAddUntil(&RK_gRunPtr->timeoutNode, timeout,
                                     deadline);
            if (timeoutErr != RK_ERR_SUCCESS)
            {
                kTimeoutNodeReset(&RK_gRunPtr->timeoutNode);
                if (timeoutErr == RK_ERR_TIMEOUT)
                {
                    kMesgClearWait_(RK_gRunPtr);
                    kTraceRecordObject(RK_gRunPtr->mesgEndpointPtr,
                                       RK_TRACE_OP_TIMEOUT, timeoutErr,
                                       RK_gRunPtr->mesgEndpointPtr->mesgQueue.size);
                }
                RK_CR_EXIT
                return (timeoutErr);
            }
        }

        RK_TASK_STATUS_CHANGE(RK_RECEIVING);
        RK_gRunPtr->mesgEndpointPtr->waitSenderPtr = fromTaskHandle;
        RK_gRunPtr->mesgEndpointPtr->waitDestPtr = mesgPPtr;
        RK_gRunPtr->mesgEndpointPtr->waitStatus = RK_ERR_SUCCESS;
        err = kWaitQEnqTail(&RK_gRunPtr->mesgEndpointPtr->waitingReceivers, RK_gRunPtr);
        kTraceRecordObject(RK_gRunPtr->mesgEndpointPtr, RK_TRACE_OP_WAIT_BLOCK,
                           err, RK_gRunPtr->mesgEndpointPtr->mesgQueue.size);
        K_ASSERT(err == RK_ERR_SUCCESS);
        if (err != RK_ERR_SUCCESS)
        {
            if (timeout != RK_WAIT_FOREVER)
            {
                RK_ERR const disarmErr =
                    kTimeoutNodeDisarm(&RK_gRunPtr->timeoutNode);
                K_ASSERT(disarmErr == RK_ERR_SUCCESS);
            }
            kMesgClearWait_(RK_gRunPtr);
            RK_gRunPtr->status = RK_RUNNING;
            RK_CR_EXIT
            return (err);
        }

        kPendCtxSwtch();
        RK_CR_EXIT
        RK_CR_ENTER

        if (RK_gRunPtr->timeOut)
        {
            RK_gRunPtr->timeOut = RK_FALSE;
            kMesgClearWait_(RK_gRunPtr);
            kTraceRecordObject(RK_gRunPtr->mesgEndpointPtr, RK_TRACE_OP_TIMEOUT,
                               RK_ERR_TIMEOUT,
                               RK_gRunPtr->mesgEndpointPtr->mesgQueue.size);
            RK_CR_EXIT
            return (RK_ERR_TIMEOUT);
        }

        if (*mesgPPtr != NULL)
        {
            kTraceRecordObject((*mesgPPtr)->poolPtr, RK_TRACE_OP_RECV,
                               RK_ERR_SUCCESS,
                               RK_gRunPtr->mesgEndpointPtr->mesgQueue.size);
            kTraceRecordObject(RK_gRunPtr->mesgEndpointPtr, RK_TRACE_OP_RECV,
                               RK_ERR_SUCCESS,
                               RK_gRunPtr->mesgEndpointPtr->mesgQueue.size);
            kMesgClearWait_(RK_gRunPtr);
            RK_CR_EXIT
            return (RK_ERR_SUCCESS);
        }
    }

    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

#endif /* RK_CONF_ASYNCH_MESG */
