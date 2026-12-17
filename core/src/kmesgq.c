/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V0.93.3  | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* COMPONENT: MESSAGE QUEUE                                                   */
/******************************************************************************/

#define RK_SOURCE_CODE

#include <kmesgq.h>
#include <klist.h>
#include <kringbuf.h>
#include <kstring.h>
#include <kapi.h>
#include <ksch.h>
#include <ksystasks.h>
#include <ktrace.h>

#if (RK_CONF_MESG_QUEUE == ON)

#define RK_MESGQ_RECV_WAIT_NORMAL ((UINT)0x0)
#define RK_MESGQ_RECV_DIRECT_DELIVER ((UINT)0xD001)


/* initialise a copied-message queue with the supplied storage and separate
 * sender and receiver wait queues. */
static RK_ERR kMesgQueueInit_(RK_MESG_QUEUE *const kobj, VOID *const bufPtr,
                              const ULONG mesgWords, ULONG const nMesg)
{
    RK_CR_AREA

    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)

    if ((kobj == NULL) || (bufPtr == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    /* message size needs to be 1, 2, 4, or 8 words */
    if ((mesgWords == 0) || (mesgWords > 8UL))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        RK_CR_EXIT
        return (RK_ERR_INVALID_MSG_SIZE);
    }

    if ((mesgWords != 1UL) && (mesgWords != 2UL))
    {
        if ((mesgWords & (4UL - 1UL)) != 0UL)
        {
            K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
            RK_CR_EXIT
            return (RK_ERR_INVALID_MSG_SIZE);
        }
    }

    if (nMesg == 0UL)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        RK_CR_EXIT
        return (RK_ERR_INVALID_DEPTH);
    }

    if (kobj->init == 1)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_DOUBLE_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_DOUBLE_INIT);
    }


#endif

    RK_ERR err = kRingBufInit(&kobj->ringBuf, bufPtr, mesgWords, nMesg);
    K_ASSERT(err == RK_ERR_SUCCESS);

    err = kListInit(&kobj->waitingReceivers);
    if (err != 0)
    {
        RK_CR_EXIT
        return (err);
    }
    err = kListInit(&kobj->waitingSenders);
    if (err != 0)
    {
        RK_CR_EXIT
        return (err);
    }
    kobj->init = 1;
    kobj->objID = RK_MESGQQUEUE_KOBJ_ID;
    kobj->objName[0] = '\0';

    kTraceRegisterObject(kobj, RK_MESGQQUEUE_KOBJ_ID);

#if (RK_CONF_MESG_QUEUE_SEND_CALLBACK == ON)

    kobj->sendNotifyCbk = NULL;

#endif
#if (RK_CONF_MESG_QUEUE_RECV_CALLBACK == ON)
    kobj->recvNotifyCbk = NULL;
#endif

    RK_CR_EXIT

    return (err);
}

RK_ERR kMesgQueueInit(RK_MESG_QUEUE *const kobj, VOID *const bufPtr,
                      const ULONG mesgWords, ULONG const nMesg)
{
    return (kMesgQueueInit_(kobj, bufPtr, mesgWords, nMesg));
}



/* Disarm a queue waiter's deadline when another operation claims the wait. */
static VOID kMesgQueueClearBlockingTimeout_(RK_TCB *const taskPtr)
{
    if (taskPtr == NULL)
    {
        return;
    }

    if (taskPtr->timeoutNode.timeoutType == RK_TIMEOUT_BLOCKING)
    {
        kRemoveTimeoutNode(&taskPtr->timeoutNode);
        taskPtr->timeoutNode.timeoutType = 0;
    }
}

/* Clear the sender's wait tag and deadline before making it ready. */
static VOID kMesgQueueClearSenderWait_(RK_TCB *const taskPtr)
{
    if (taskPtr == NULL)
    {
        return;
    }

    taskPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
    kMesgQueueClearBlockingTimeout_(taskPtr);
}

/* Check that the queue has space and the sender's wait has yet to expire. */
static RK_BOOL kMesgQueueSenderEligible_(RK_MESG_QUEUE const *const kobj,
                                         RK_TCB const *const taskPtr)
{
    if ((kobj == NULL) || (taskPtr == NULL))
    {
        return (RK_FALSE);
    }


    return ((kobj->ringBuf.nFull < kobj->ringBuf.maxBuf) &&
            (kTimeoutNodeExpired(&taskPtr->timeoutNode) == RK_FALSE));
}

/* Remove the first eligible receiver and reset its wait tag. The caller
 * holds the critical section. */
static RK_ERR kMesgQueueDeqNormalReceiver_(RK_MESG_QUEUE *const kobj,
                                           RK_TCB **const recvTaskPPtr)
{
    if ((kobj == NULL) || (recvTaskPPtr == NULL))
    {
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->waitingReceivers.size == 0U)
    {
        *recvTaskPPtr = NULL;
        return (RK_ERR_EMPTY_WAITING_QUEUE);
    }

    RK_ERR const err = kWaitQDeq(&kobj->waitingReceivers, recvTaskPPtr);
    if (err == RK_ERR_SUCCESS)
    {
        (*recvTaskPPtr)->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
    }

    return (err);
}


/* Ready one receiver to retry reading the queue and disarm its previous
 * wait. */
static VOID kMesgQueueWakeNormalReceiverIfAny_(RK_MESG_QUEUE *const kobj)
{
    RK_TCB *freeTaskPtr = NULL;

    if (kMesgQueueDeqNormalReceiver_(kobj, &freeTaskPtr) != RK_ERR_SUCCESS)
    {
        return;
    }

    kMesgQueueClearBlockingTimeout_(freeTaskPtr);
    freeTaskPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
    kTraceRecordObject(kobj, RK_TRACE_OP_WAKE, RK_ERR_SUCCESS,
                       kobj->waitingReceivers.size);
    kReadySwtch(freeTaskPtr);
}

/* Copy one item using the queue's configured item size. */
static inline VOID kMesgQueueCopy_(RK_MESG_QUEUE const *const kobj,
                                   VOID *const recvPtr,
                                   VOID const *const sendPtr)
{
    ULONG const nBytes = kobj->ringBuf.dataSize * RK_WORD_SIZE;
    RK_MEMCPY(recvPtr, sendPtr, nBytes);
}

/* Deliver directly to a waiting receiver when the ring buffer is empty,
 * then disarm and ready the receiver. */
static RK_BOOL kMesgQueueDirectSendIfAny_(RK_MESG_QUEUE *const kobj,
                                          VOID const *const sendPtr,
                                          RK_TRACE_OP const traceOp,
                                          RK_BOOL const notifySend)
{
    RK_TCB *recvTaskPtr = NULL;

    if (kobj->ringBuf.nFull != 0UL)
    {
        return (RK_FALSE);
    }

    if (kMesgQueueDeqNormalReceiver_(kobj, &recvTaskPtr) != RK_ERR_SUCCESS)
    {
        return (RK_FALSE);
    }

    K_ASSERT(recvTaskPtr != NULL);
    K_ASSERT(recvTaskPtr->status == RK_RECEIVING);
    K_ASSERT(recvTaskPtr->mesgQueueRecvBufPtr != NULL);

    kMesgQueueCopy_(kobj, recvTaskPtr->mesgQueueRecvBufPtr, sendPtr);
    recvTaskPtr->mesgQueueRecvBufPtr = NULL;
    recvTaskPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_DIRECT_DELIVER;
    kMesgQueueClearBlockingTimeout_(recvTaskPtr);
    kTraceRecordObject(kobj, traceOp, RK_ERR_SUCCESS, kobj->ringBuf.nFull);

#if (RK_CONF_MESG_QUEUE_SEND_CALLBACK == ON)
    if ((notifySend == RK_TRUE) && (kobj->sendNotifyCbk != NULL))
    {
        kobj->sendNotifyCbk(kobj);
    }
#else
    (VOID)notifySend;
#endif

    kTraceRecordObject(kobj, RK_TRACE_OP_WAKE, RK_ERR_SUCCESS,
                       kobj->waitingReceivers.size);
    kReadySwtch(recvTaskPtr);
    return (RK_TRUE);
}

/* Ready the first sender eligible to retry after space becomes available in
 * the queue. */
static VOID kMesgQueueWakeSenderIfAny_(RK_MESG_QUEUE *const kobj)
{
    if ((kobj == NULL) || (kobj->waitingSenders.size == 0UL))
    {
        return;
    }

    RK_TCB *freeTaskPtr = NULL;
    RK_NODE *nodePtr = kobj->waitingSenders.listDummy.nextPtr;

    while (nodePtr != &kobj->waitingSenders.listDummy)
    {
        RK_TCB *const taskPtr = K_GET_TCB_ADDR(nodePtr);
        if (kMesgQueueSenderEligible_(kobj, taskPtr
                                      ) == RK_TRUE)
        {
            freeTaskPtr = taskPtr;
            break;
        }
        nodePtr = nodePtr->nextPtr;
    }

    if (freeTaskPtr == NULL)
    {
        return;
    }

    RK_ERR const err = kWaitQRemove(&kobj->waitingSenders, freeTaskPtr);
    K_ASSERT(err == RK_ERR_SUCCESS);
    kMesgQueueClearSenderWait_(freeTaskPtr);
    kTraceRecordObject(kobj, RK_TRACE_OP_WAKE, RK_ERR_SUCCESS,
                       kobj->waitingSenders.size);
    kReadySwtch(freeTaskPtr);
}

#if (RK_CONF_MESG_QUEUE_SEND_CALLBACK == ON) || \
    (RK_CONF_MESG_QUEUE_RECV_CALLBACK == ON)
/* Validate the queue object before changing a notification callback. */
static RK_ERR kMesgQueueCheckCbk_(RK_MESG_QUEUE const *const kobj)
{
#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->objID != RK_MESGQQUEUE_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        return (RK_ERR_INVALID_OBJ);
    }

    if (kobj->init == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        return (RK_ERR_OBJ_NULL);
    }
#else
    (VOID)kobj;
#endif
    return (RK_ERR_SUCCESS);
}
#endif

#if (RK_CONF_MESG_QUEUE_SEND_CALLBACK == ON)
RK_ERR kMesgQueueInstallSendCbk(RK_MESG_QUEUE *const kobj,
                                VOID (*cbk)(RK_MESG_QUEUE *))
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR const err = kMesgQueueCheckCbk_(kobj);
    if (err == RK_ERR_SUCCESS)
        kobj->sendNotifyCbk = cbk;
    RK_CR_EXIT
    return (err);
}
#endif

#if (RK_CONF_MESG_QUEUE_RECV_CALLBACK == ON)
RK_ERR kMesgQueueInstallRecvCbk(RK_MESG_QUEUE *const kobj,
                                VOID (*cbk)(RK_MESG_QUEUE *))
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR const err = kMesgQueueCheckCbk_(kobj);
    if (err == RK_ERR_SUCCESS)
        kobj->recvNotifyCbk = cbk;
    RK_CR_EXIT
    return (err);
}
#endif

RK_ERR kMesgQueueSend(RK_MESG_QUEUE *const kobj, VOID *const sendPtr,
                      const RK_TICK timeout)
{
    RK_CR_AREA
    RK_CR_ENTER

    RK_TICK const deadline = K_TICK_ADD(kTickGet(), timeout);

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->objID != RK_MESGQQUEUE_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (kobj->init == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (K_BLOCKING_ON_ISR(timeout))
    {

        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if (sendPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }
#endif
    if (kobj->ringBuf.nFull >= kobj->ringBuf.maxBuf)
    { /* Queue full */
        if (timeout == 0)
        {
            kTraceRecordObject(kobj, RK_TRACE_OP_SEND, RK_ERR_BUFFER_FULL,
                               kobj->ringBuf.nFull);
            RK_CR_EXIT
            return (RK_ERR_BUFFER_FULL);
        }

        do
        {
            if ((timeout != RK_WAIT_FOREVER) && (timeout > 0))
            {
                RK_gRunPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
                RK_COMPILER_BARRIER
                RK_ERR const err =
                    kTimeoutNodeAddUntil(&RK_gRunPtr->timeoutNode, timeout,
                                         deadline);
                if (err != RK_ERR_SUCCESS)
                {
                    RK_gRunPtr->timeoutNode.timeoutType = 0;
                    kTraceRecordObject(kobj,
                                       (err == RK_ERR_TIMEOUT) ? RK_TRACE_OP_TIMEOUT
                                                               : RK_TRACE_OP_SEND,
                                       err, kobj->waitingSenders.size);
                    RK_CR_EXIT
                    return (err);
                }
            }
            RK_gRunPtr->status = RK_SENDING;
            RK_gRunPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
            kTraceRecordObject(kobj, RK_TRACE_OP_SEND_BLOCK, RK_ERR_SUCCESS,
                               kobj->waitingSenders.size + 1UL);
            kWaitQEnqByPrio(&kobj->waitingSenders, RK_gRunPtr);

            kPendCtxSwtch();
            RK_CR_EXIT
            RK_CR_ENTER
            if (RK_gRunPtr->timeOut)
            {
                RK_gRunPtr->timeOut = RK_FALSE;
                RK_gRunPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
                kTraceRecordObject(kobj, RK_TRACE_OP_TIMEOUT, RK_ERR_TIMEOUT,
                                   kobj->waitingSenders.size);
                RK_CR_EXIT
                return (RK_ERR_TIMEOUT);
            }
            if ((timeout != RK_WAIT_FOREVER) && (timeout > 0) &&
                (RK_gRunPtr->timeoutNode.timeoutType == RK_TIMEOUT_BLOCKING))
            {
                kRemoveTimeoutNode(&RK_gRunPtr->timeoutNode);
                RK_gRunPtr->timeoutNode.timeoutType = 0;
            }
        } while (kobj->ringBuf.nFull >= kobj->ringBuf.maxBuf);
    }

    if (kMesgQueueDirectSendIfAny_(kobj, sendPtr, RK_TRACE_OP_SEND,
                                   RK_TRUE) == RK_TRUE)
    {
        RK_CR_EXIT
        return (RK_ERR_SUCCESS);
    }

    kRingBufWrite(&kobj->ringBuf, (ULONG const *)sendPtr);
    kTraceRecordObject(kobj, RK_TRACE_OP_SEND, RK_ERR_SUCCESS,
                       kobj->ringBuf.nFull);

#if (RK_CONF_MESG_QUEUE_SEND_CALLBACK == ON)
    if (kobj->sendNotifyCbk)
        kobj->sendNotifyCbk(kobj);
#endif
    K_ASSERT(kobj->ringBuf.nFull <= kobj->ringBuf.maxBuf);
    /* unblock a normal reader, if any */
    kMesgQueueWakeNormalReceiverIfAny_(kobj);
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

RK_ERR kMesgQueueRecv(RK_MESG_QUEUE *const kobj, VOID *const recvPtr,
                      const RK_TICK timeout)
{
    RK_CR_AREA
    RK_CR_ENTER

    RK_TICK const deadline = K_TICK_ADD(kTickGet(), timeout);

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->objID != RK_MESGQQUEUE_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (kobj->init == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (K_BLOCKING_ON_ISR(timeout))
    {

        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if (recvPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

#endif

    if ((kobj->ringBuf.nFull == 0)
        )
    {
        if (timeout == RK_NO_WAIT)
        {
            kTraceRecordObject(kobj, RK_TRACE_OP_RECV, RK_ERR_BUFFER_EMPTY,
                               kobj->ringBuf.nFull);
            RK_CR_EXIT
            return (RK_ERR_BUFFER_EMPTY);
        }
        do
        {
            if ((timeout != RK_WAIT_FOREVER) && (timeout > 0))
            {
                RK_gRunPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
                RK_COMPILER_BARRIER

                RK_ERR const err =
                    kTimeoutNodeAddUntil(&RK_gRunPtr->timeoutNode, timeout,
                                         deadline);
                if (err != RK_ERR_SUCCESS)
                {
                    RK_gRunPtr->timeoutNode.timeoutType = 0;
                    kTraceRecordObject(kobj,
                                       (err == RK_ERR_TIMEOUT) ? RK_TRACE_OP_TIMEOUT
                                                               : RK_TRACE_OP_RECV,
                                       err, kobj->waitingReceivers.size);
                    RK_gRunPtr->mesgQueueRecvBufPtr = NULL;
                    RK_CR_EXIT
                    return (err);
                }
            }
            RK_gRunPtr->status = RK_RECEIVING;
            RK_gRunPtr->mesgQueueRecvBufPtr = recvPtr;
            RK_gRunPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
            kTraceRecordObject(kobj, RK_TRACE_OP_RECV_BLOCK, RK_ERR_SUCCESS,
                               kobj->waitingReceivers.size + 1UL);
            kWaitQEnqByPrio(&kobj->waitingReceivers, RK_gRunPtr);

            kPendCtxSwtch();

            RK_CR_EXIT
            RK_CR_ENTER
            if (RK_gRunPtr->timeOut)
            {
                RK_gRunPtr->timeOut = RK_FALSE;
                RK_gRunPtr->mesgQueueRecvBufPtr = NULL;
                RK_gRunPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
                kTraceRecordObject(kobj, RK_TRACE_OP_TIMEOUT, RK_ERR_TIMEOUT,
                                   kobj->waitingReceivers.size);
                RK_CR_EXIT
                return (RK_ERR_TIMEOUT);
            }
            if ((timeout != RK_WAIT_FOREVER) && (timeout > 0) &&
                (RK_gRunPtr->timeoutNode.timeoutType == RK_TIMEOUT_BLOCKING))
            {
                kRemoveTimeoutNode(&RK_gRunPtr->timeoutNode);
                RK_gRunPtr->timeoutNode.timeoutType = 0;
            }
            if (RK_gRunPtr->timeoutNode.waitInfo ==
                RK_MESGQ_RECV_DIRECT_DELIVER)
            {
                RK_gRunPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
                RK_gRunPtr->mesgQueueRecvBufPtr = NULL;
                /*
                 * A sender woken by a previous buffered receive may deliver
                 * directly to us. Other senders can still be queued even
                 * though that delivery left buffer capacity available.
                 */
                if (kobj->ringBuf.nFull < kobj->ringBuf.maxBuf)
                {
                    kMesgQueueWakeSenderIfAny_(kobj);
                }
                kTraceRecordObject(kobj, RK_TRACE_OP_RECV, RK_ERR_SUCCESS,
                                   kobj->ringBuf.nFull);
#if (RK_CONF_MESG_QUEUE_RECV_CALLBACK == ON)
                if (kobj->recvNotifyCbk != NULL)
                    kobj->recvNotifyCbk(kobj);
#endif
                RK_CR_EXIT
                return (RK_ERR_SUCCESS);
            }
        } while (kobj->ringBuf.nFull == 0UL);
    }

    kRingBufRead(&kobj->ringBuf, (ULONG *)recvPtr);
    RK_gRunPtr->mesgQueueRecvBufPtr = NULL;
    kTraceRecordObject(kobj, RK_TRACE_OP_RECV, RK_ERR_SUCCESS,
                       kobj->ringBuf.nFull);
    /* unlock a writer, if any */
    kMesgQueueWakeSenderIfAny_(kobj);
#if (RK_CONF_MESG_QUEUE_RECV_CALLBACK == ON)
    if (kobj->recvNotifyCbk != NULL)
        kobj->recvNotifyCbk(kobj);
#endif
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

#if (RK_CONF_MESG_QUEUE_PEEK == ON)
RK_ERR kMesgQueuePeek(RK_MESG_QUEUE const *const kobj, VOID *const recvPtr)
{
    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->objID != RK_MESGQQUEUE_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (kobj->init == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (recvPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

#endif

    if ((kobj->ringBuf.nFull == 0)
        )
    {
        RK_CR_EXIT
        return (RK_ERR_BUFFER_EMPTY);
    }

    kRingBufPeek(&kobj->ringBuf, (ULONG *)recvPtr);

    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
#endif /* RK_CONF_MESG_QUEUE_PEEK */

#if (RK_CONF_MESG_QUEUE_JAM == ON)
RK_ERR kMesgQueueJam(RK_MESG_QUEUE *const kobj, VOID *const sendPtr,
                     const RK_TICK timeout)
{
    RK_CR_AREA
    RK_CR_ENTER

    RK_TICK const deadline = K_TICK_ADD(kTickGet(), timeout);

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->objID != RK_MESGQQUEUE_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (kobj->init == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (K_BLOCKING_ON_ISR(timeout))
    {

        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    if (sendPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

#endif
    if (kobj->ringBuf.nFull >= kobj->ringBuf.maxBuf)
    { /* Queue full */
        if (timeout == RK_NO_WAIT)
        {
            kTraceRecordObject(kobj, RK_TRACE_OP_JAM, RK_ERR_BUFFER_FULL,
                               kobj->ringBuf.nFull);
            RK_CR_EXIT
            return (RK_ERR_BUFFER_FULL);
        }

        do
        {
            if ((timeout != RK_WAIT_FOREVER) && (timeout > 0))
            {
                RK_gRunPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
                RK_COMPILER_BARRIER

                RK_ERR const err =
                    kTimeoutNodeAddUntil(&RK_gRunPtr->timeoutNode, timeout,
                                         deadline);
                if (err != RK_ERR_SUCCESS)
                {
                    RK_gRunPtr->timeoutNode.timeoutType = 0;
                    kTraceRecordObject(kobj,
                                       (err == RK_ERR_TIMEOUT) ? RK_TRACE_OP_TIMEOUT
                                                               : RK_TRACE_OP_JAM,
                                       err, kobj->waitingSenders.size);
                    RK_CR_EXIT
                    return (err);
                }
            }
            RK_gRunPtr->status = RK_SENDING;
            RK_gRunPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
            kTraceRecordObject(kobj, RK_TRACE_OP_JAM_BLOCK, RK_ERR_SUCCESS,
                               kobj->waitingSenders.size + 1UL);

            kWaitQEnqByPrio(&kobj->waitingSenders, RK_gRunPtr);

            kPendCtxSwtch();
            RK_CR_EXIT
            RK_CR_ENTER
            if (RK_gRunPtr->timeOut)
            {
                RK_gRunPtr->timeOut = RK_FALSE;
                RK_gRunPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
                kTraceRecordObject(kobj, RK_TRACE_OP_TIMEOUT, RK_ERR_TIMEOUT,
                                   kobj->waitingSenders.size);
                RK_CR_EXIT
                return (RK_ERR_TIMEOUT);
            }
            if ((timeout != RK_WAIT_FOREVER) && (timeout > 0) &&
                (RK_gRunPtr->timeoutNode.timeoutType == RK_TIMEOUT_BLOCKING))
            {
                kRemoveTimeoutNode(&RK_gRunPtr->timeoutNode);
                RK_gRunPtr->timeoutNode.timeoutType = 0;
            }
        } while (kobj->ringBuf.nFull >= kobj->ringBuf.maxBuf);
    }

    if (kMesgQueueDirectSendIfAny_(kobj, sendPtr, RK_TRACE_OP_JAM,
                                   RK_TRUE) == RK_TRUE)
    {
        RK_CR_EXIT
        return (RK_ERR_SUCCESS);
    }

    kRingBufJam(&kobj->ringBuf, (ULONG const *)sendPtr);
    kTraceRecordObject(kobj, RK_TRACE_OP_JAM, RK_ERR_SUCCESS,
                       kobj->ringBuf.nFull);

#if (RK_CONF_MESG_QUEUE_SEND_CALLBACK == ON)

    if (kobj->sendNotifyCbk)
        kobj->sendNotifyCbk(kobj);

#endif

    /* unblock a reader, if any */
    kMesgQueueWakeNormalReceiverIfAny_(kobj);
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
#endif /* RK_CONF_MESG_QUEUE_JAM */

#if (RK_CONF_MESG_QUEUE_QUERY == ON)
RK_ERR kMesgQueueQuery(RK_MESG_QUEUE const *const kobj, UINT *const nMesgPtr,
                       UINT *const nWaitRPtr, UINT *const nWaitSPtr)
{
    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }
    if (!kobj->init)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if (kobj->objID != RK_MESGQQUEUE_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

#endif

    if ((nMesgPtr == NULL) && (nWaitRPtr == NULL) && (nWaitSPtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    if (nMesgPtr != NULL)
    {
        *nMesgPtr = (UINT)kobj->ringBuf.nFull;
    }
    if (nWaitRPtr != NULL)
    {
        *nWaitRPtr = (UINT)kobj->waitingReceivers.size;
    }
    if (nWaitSPtr != NULL)
    {
        *nWaitSPtr = (UINT)kobj->waitingSenders.size;
    }

    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
#endif /* RK_CONF_MESG_QUEUE_QUERY */

#if (RK_CONF_MESG_QUEUE_RESET == ON)
RK_ERR kMesgQueueReset(RK_MESG_QUEUE *const kobj)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->init == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_DOUBLE_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

#endif

    UINT toWakeR = kobj->waitingReceivers.size;
    UINT toWakeS = kobj->waitingSenders.size;
    UINT toWake = toWakeR + toWakeS;
    /* Defer only when running in ISR context; handle multi-wake inline
       otherwise to avoid re-enqueue loops when the PostProc worker invokes this
       helper. */
    if ((toWake > 0U) && kIsISR())
    {
        RK_CR_EXIT
        return (
            kPostProcJobEnq(RK_POSTPROC_JOB_MESGQ_RESET, (VOID *)kobj, toWake));
    }

    kRingBufReset(&kobj->ringBuf);
    kTraceRecordObject(kobj, RK_TRACE_OP_RESET, RK_ERR_SUCCESS, toWake);

#if (RK_CONF_MESG_QUEUE_SEND_CALLBACK == ON)

    kobj->sendNotifyCbk = NULL;
#endif

#if (RK_CONF_MESG_QUEUE_RECV_CALLBACK == ON)
    kobj->recvNotifyCbk = NULL;
#endif

    if (toWake == 0U)
    {
        RK_CR_EXIT
        return (RK_ERR_SUCCESS);
    }

    RK_TCB *chosenTCBPtr = NULL;
    for (UINT i = 0U; i < toWakeR; i++)
    {
        RK_TCB *nextTCBPtr = NULL;
        if (kWaitQDeq(&kobj->waitingReceivers, &nextTCBPtr) != RK_ERR_SUCCESS)
        {
            break;
        }
        if (nextTCBPtr->timeoutNode.timeoutType == RK_TIMEOUT_BLOCKING)
        {
            kRemoveTimeoutNode(&nextTCBPtr->timeoutNode);
            nextTCBPtr->timeoutNode.timeoutType = 0;
        }
        nextTCBPtr->timeoutNode.waitInfo = RK_MESGQ_RECV_WAIT_NORMAL;
        nextTCBPtr->mesgQueueRecvBufPtr = NULL;
        kReadyNoSwtch(nextTCBPtr);
        if ((chosenTCBPtr == NULL) ||
            (nextTCBPtr->priority < chosenTCBPtr->priority))
        {
            chosenTCBPtr = nextTCBPtr;
        }
    }
    for (UINT i = 0U; i < toWakeS; i++)
    {
        RK_TCB *nextTCBPtr = NULL;
        if (kWaitQDeq(&kobj->waitingSenders, &nextTCBPtr) != RK_ERR_SUCCESS)
        {
            break;
        }
        kMesgQueueClearSenderWait_(nextTCBPtr);
        kReadyNoSwtch(nextTCBPtr);
        if ((chosenTCBPtr == NULL) ||
            (nextTCBPtr->priority < chosenTCBPtr->priority))
        {
            chosenTCBPtr = nextTCBPtr;
        }
    }
    if (chosenTCBPtr != NULL)
    {
        kReschedTask(chosenTCBPtr);
    }
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
#endif /* RK_CONF_MESG_QUEUE_RESET */

#if (RK_CONF_MESG_QUEUE_OVERWRITE == ON)
/* this works only for N=1 */
RK_ERR kMesgQueuePostOvw(RK_MESG_QUEUE *const kobj, VOID *sendPtr)
{
    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->objID != RK_MESGQQUEUE_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (kobj->init == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (sendPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

#endif

    if (kobj->ringBuf.maxBuf > 1)
    {
        RK_CR_EXIT
        return (RK_ERR_MESGQ_NOT_A_MBOX);
    }


    if (kMesgQueueDirectSendIfAny_(kobj, sendPtr, RK_TRACE_OP_SEND,
                                   RK_FALSE) == RK_TRUE)
    {
        RK_CR_EXIT
        return (RK_ERR_SUCCESS);
    }

    RK_BOOL wasEmpty = RK_FALSE;

    if (kobj->ringBuf.nFull == 0)
    {
        wasEmpty = RK_TRUE;
    }

    kRingBufOverwrite(&kobj->ringBuf, (ULONG const *)sendPtr);
    kTraceRecordObject(kobj, RK_TRACE_OP_SEND, RK_ERR_SUCCESS,
                       kobj->ringBuf.nFull);

    if (wasEmpty)
    {
        kMesgQueueWakeNormalReceiverIfAny_(kobj);
    }

    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
#endif /* RK_CONF_MESG_QUEUE_OVERWRITE */


#endif /* RK_CONF_MESG_QUEUE */
