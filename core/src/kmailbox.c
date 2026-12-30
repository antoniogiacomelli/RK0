/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/** VERSION: V0.95.1  | www.rkernel0.org                                      */
/******************************************************************************/
/* COMPONENT: SINGLE-SLOT MAILBOX                                             */
/******************************************************************************/

#define RK_SOURCE_CODE
#include <kmailbox.h>
#include <kdynobjs.h>
#include <ksch.h>
#include <klist.h>
#include <ktimer.h>
#include <ktrace.h>

#if (RK_CONF_MAILBOX == ON)

/* We define a MAILBOX WORD so it can access objects of types it is unaware of with no aliasing faults 
   together with the checking for 1, 2, 4 or 8 words objects we should be safe.
*/
typedef ULONG RK_MAILBOX_WORD __attribute__((__may_alias__));

static inline VOID kMailboxCopy_(VOID *destination, VOID const *source, ULONG words)
{
    RK_MAILBOX_WORD *dst = destination;
    RK_MAILBOX_WORD const *src = source;
    while (words != 0UL)
    {
        *dst++ = *src++;
        --words;
    }
}

#if (RK_CONF_ERR_CHECK == ON)
static RK_ERR kMailboxResult_(RK_ERR const err)
{
    switch (err)
    {
        case RK_ERR_OBJ_NULL: K_ERR_HANDLER(RK_FAULT_OBJ_NULL); break;
        case RK_ERR_OBJ_NOT_INIT: K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT); break;
        case RK_ERR_INVALID_OBJ: K_ERR_HANDLER(RK_FAULT_INVALID_OBJ); break;
        case RK_ERR_OBJ_DOUBLE_INIT: K_ERR_HANDLER(RK_FAULT_OBJ_DOUBLE_INIT); break;
        case RK_ERR_INVALID_PARAM:
        case RK_ERR_INVALID_MSG_SIZE: K_ERR_HANDLER(RK_FAULT_INVALID_PARAM); break;
        case RK_ERR_INVALID_ISR_PRIMITIVE:
            K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE); break;
        case RK_ERR_INVALID_TIMEOUT: K_ERR_HANDLER(RK_FAULT_INVALID_TIMEOUT); break;
        case RK_ERR_NOT_OWNER: K_ERR_HANDLER(RK_FAULT_INVALID_OWNER); break;
        default: break;
    }
    return (err);
}

static RK_ERR kMailboxCheck_(RK_MAILBOX const *const mboxPtr)
{
    if (mboxPtr == NULL)
        return (RK_ERR_OBJ_NULL);
    if (mboxPtr->init != RK_TRUE)
        return (RK_ERR_OBJ_NOT_INIT);
    if (mboxPtr->objID != RK_MAILBOX_KOBJ_ID)
        return (RK_ERR_INVALID_OBJ);
    return (RK_ERR_SUCCESS);
}

/* Validate the public transfer arguments when error checking is enabled. */
static RK_ERR kMailboxCheckTransfer_(RK_MAILBOX const *const mboxPtr,
                                     VOID const *const mesgPtr,
                                     RK_TICK const timeout)
{
    RK_ERR const err = kMailboxCheck_(mboxPtr);
    if (err != RK_ERR_SUCCESS)
        return (err);
    if (mesgPtr == NULL)
        return (RK_ERR_OBJ_NULL);
    if (!RK_IS_WORD_ALIGNED((UINTPTR)mesgPtr))
        return (RK_ERR_INVALID_PARAM);
    if ((timeout != RK_WAIT_FOREVER) && (timeout > RK_MAX_PERIOD))
        return (RK_ERR_INVALID_TIMEOUT);
    if ((timeout != RK_NO_WAIT) && (kIsISR() || (RK_gRunPtr == NULL)))
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    return (RK_ERR_SUCCESS);
}
#endif /* RK_CONF_ERR_CHECK */

RK_ERR kMailboxInit(RK_MAILBOX *const mboxPtr, VOID *const bufPtr,
                    ULONG const mesgWords, RK_TASK_HANDLE const owner)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    RK_ERR err = RK_ERR_SUCCESS;
    if ((mboxPtr == NULL) || (bufPtr == NULL))
        err = RK_ERR_OBJ_NULL;
    else if (kIsISR())
        err = RK_ERR_INVALID_ISR_PRIMITIVE;
    else if (mboxPtr->init == RK_TRUE)
        err = RK_ERR_OBJ_DOUBLE_INIT;
    else if (!RK_IS_WORD_ALIGNED((UINTPTR)bufPtr))
        err = RK_ERR_INVALID_PARAM;
    else if ((mesgWords != 1UL) && (mesgWords != 2UL) &&
             (mesgWords != 4UL) && (mesgWords != 8UL))
        err = RK_ERR_INVALID_MSG_SIZE;
    else if ((owner != NULL) && (owner->init != RK_TRUE))
        err = RK_ERR_OBJ_NOT_INIT;
    else if ((owner != NULL) && (owner->status == RK_TASK_TERMINATING))
        err = RK_ERR_TASK_INVALID_ST;
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (kMailboxResult_(err));
    }
#endif

    kListInit(&mboxPtr->waitingSenders);
    kListInit(&mboxPtr->waitingReceivers);
    mboxPtr->owner = owner;
    if (owner != NULL)
    {
        RK_ERR const linkErr = kListAddTail(&owner->ownedMailboxList, &mboxPtr->ownerNode);
        K_ASSERT(linkErr == RK_ERR_SUCCESS);
        if (linkErr != RK_ERR_SUCCESS)
        {
            RK_CR_EXIT
            return (linkErr);
        }
    }
    mboxPtr->bufPtr = bufPtr;
    mboxPtr->mesgWords = mesgWords;
    mboxPtr->full = RK_FALSE;
    mboxPtr->nItems = 0UL;
    mboxPtr->sendNotifyCbk = NULL;
    mboxPtr->recvNotifyCbk = NULL;
    mboxPtr->objID = RK_MAILBOX_KOBJ_ID;
    mboxPtr->objName[0] = '\0';
    mboxPtr->init = RK_TRUE;
    kTraceRegisterObject(mboxPtr, RK_MAILBOX_KOBJ_ID);
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

RK_ERR kMailboxDetach(RK_MAILBOX *const mboxPtr)
{
    RK_ERR err = RK_ERR_SUCCESS;
#if (RK_CONF_ERR_CHECK == ON)
    err = kMailboxCheck_(mboxPtr);
    if (err != RK_ERR_SUCCESS)
        return (kMailboxResult_(err));
#endif
    if ((mboxPtr->full == RK_TRUE) ||
        (mboxPtr->waitingSenders.size != 0UL) ||
        (mboxPtr->waitingReceivers.size != 0UL))
        return (RK_ERR_TASK_INVALID_ST);
    if (mboxPtr->owner != NULL)
    {
        err = kListRemove(&mboxPtr->owner->ownedMailboxList, &mboxPtr->ownerNode);
        K_ASSERT(err == RK_ERR_SUCCESS);
    }
    return (err);
}

RK_ERR kMailboxDeinit(RK_MAILBOX *const mboxPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    RK_ERR err = RK_ERR_SUCCESS;
    /* Callbacks run with interrupts masked and may still be using the object. */
    if (kIsISR())
        err = RK_ERR_INVALID_ISR_PRIMITIVE;
    else if (RK_crState != 0U)
        err = RK_ERR_TASK_INVALID_ST;
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
    else if (kDynObjOwnsMailbox(mboxPtr) == RK_TRUE)
        err = RK_ERR_INVALID_OBJ;
#endif
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (kMailboxResult_(err));
    }
#endif
    RK_ERR const detachErr = kMailboxDetach(mboxPtr);
    if (detachErr != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (detachErr);
    }
    kTraceUnregisterObject(mboxPtr);
    mboxPtr->init = RK_FALSE;
    mboxPtr->objID = RK_INVALID_KOBJ;
    mboxPtr->owner = NULL;
    mboxPtr->bufPtr = NULL;
    mboxPtr->sendNotifyCbk = NULL;
    mboxPtr->recvNotifyCbk = NULL;
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

RK_ERR kMboxInstallSendCbk(RK_MAILBOX *const mboxPtr, RK_MAILBOX_CALLBACK const cbk)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    RK_ERR const err = kMailboxCheck_(mboxPtr);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (kMailboxResult_(err));
    }
#endif
    mboxPtr->sendNotifyCbk = cbk;
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

RK_ERR kMboxInstallRecvCbk(RK_MAILBOX *const mboxPtr, RK_MAILBOX_CALLBACK const cbk)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    RK_ERR const err = kMailboxCheck_(mboxPtr);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (kMailboxResult_(err));
    }
#endif
    mboxPtr->recvNotifyCbk = cbk;
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

/* Deliver notifications with the transfer committed and interrupts masked. */
static VOID kMailboxNotify_(RK_MAILBOX *const mboxPtr,
                            RK_MAILBOX_CALLBACK const first,
                            RK_MAILBOX_CALLBACK const second)
{
    if (first != NULL)
        first(mboxPtr);
    if (second != NULL)
        second(mboxPtr);
}

/* A pending transfer keeps its message pointer in waitInfo and its mailbox
 * dependency until delivery or timeout. */
static RK_ERR kMailboxQueueWait_(RK_MAILBOX *const mboxPtr,
                                 RK_TCBQ *const queuePtr,
                                 VOID const *const mesgPtr,
                                 RK_TICK const timeout,
                                 RK_TASK_STATUS const status)
{
    RK_TCB *const taskPtr = RK_gRunPtr;
#if (RK_CONF_ERR_CHECK == ON)
    if ((taskPtr->waitingMailboxPtr != NULL) || (taskPtr->waitingQueuePtr != NULL))
        return (RK_ERR_TASK_INVALID_ST);
#endif

    RK_ERR err = RK_ERR_SUCCESS;
    if (timeout != RK_WAIT_FOREVER)
    {
        taskPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
        err = kTimeoutNodeAdd(&taskPtr->timeoutNode, timeout);
        if (err != RK_ERR_SUCCESS)
        {
            kTimeoutNodeReset(&taskPtr->timeoutNode);
            return (err);
        }
    }
    err = kWaitQEnqByPrio(queuePtr, taskPtr);
    if (err != RK_ERR_SUCCESS)
    {
        if (kTimeoutNodeIsArmed(&taskPtr->timeoutNode) == RK_TRUE)
            kTimeoutNodeDisarm(&taskPtr->timeoutNode);
        return (err);
    }
    taskPtr->timeOut = RK_FALSE;
    taskPtr->timeoutNode.waitInfo = (UINTPTR)mesgPtr;
    taskPtr->waitingMailboxPtr = mboxPtr;
    RK_TASK_STATUS_CHANGE(status);
    return (RK_ERR_SUCCESS);
}

static RK_ERR kMailboxWaitResult_(VOID)
{
    RK_TCB *const taskPtr = RK_gRunPtr;
    if (taskPtr->timeOut == RK_TRUE)
    {
        taskPtr->timeOut = RK_FALSE;
        return (RK_ERR_TIMEOUT);
    }
    return (RK_ERR_SUCCESS);
}

/* A committed copy releases the waiter and cancels its deadline before it
 * can resume. Its waitInfo has already been consumed. */
static RK_ERR kMailboxWake_(RK_TCB *const taskPtr)
{
    if (kTimeoutNodeIsArmed(&taskPtr->timeoutNode) == RK_TRUE)
    {
        RK_ERR const err = kTimeoutNodeDisarm(&taskPtr->timeoutNode);
        K_ASSERT(err == RK_ERR_SUCCESS);
    }
    else
        kTimeoutNodeReset(&taskPtr->timeoutNode);

    taskPtr->waitingMailboxPtr = NULL;
    RK_ERR const err = kReadySwtch(taskPtr);
    return (((err == RK_ERR_RESCHED_PENDING) ||
             (err == RK_ERR_RESCHED_NOT_NEEDED)) ? RK_ERR_SUCCESS : err);
}

/* Hand a message directly to a waiting receiver, or commit it to the slot. */
static RK_ERR kMailboxDeposit_(RK_MAILBOX *const mboxPtr, VOID const *const mesgPtr,
                               RK_TRACE_OP const op)
{
    RK_TCB *receiverPtr = NULL;
    RK_ERR err = RK_ERR_SUCCESS;
    if ((mboxPtr->waitingReceivers.size != 0UL) &&
        (kWaitQDeq(&mboxPtr->waitingReceivers, &receiverPtr) == RK_ERR_SUCCESS))
    {
        K_ASSERT(mboxPtr->full == RK_FALSE);
        kMailboxCopy_((VOID *)receiverPtr->timeoutNode.waitInfo, mesgPtr,
                      mboxPtr->mesgWords);
        err = kMailboxWake_(receiverPtr);
    }
    else
    {
        kMailboxCopy_(mboxPtr->bufPtr, mesgPtr, mboxPtr->mesgWords);
        mboxPtr->full = RK_TRUE;
    }
    kTraceRecordObject(mboxPtr, op, err, mboxPtr->full);
    if (err == RK_ERR_SUCCESS)
        kMailboxNotify_(mboxPtr, mboxPtr->sendNotifyCbk,
                        (receiverPtr != NULL) ? mboxPtr->recvNotifyCbk : NULL);
    return (err);
}

/* Consume the slot and give the freed space to the highest-priority live
 * sender before another sender can acquire it. */
static RK_ERR kMailboxTake_(RK_MAILBOX *const mboxPtr, VOID *const mesgPtr)
{
    RK_BOOL const hadSenders = (RK_BOOL)(mboxPtr->waitingSenders.size != 0UL);
    kMailboxCopy_(mesgPtr, mboxPtr->bufPtr, mboxPtr->mesgWords);
    RK_TCB *senderPtr = NULL;
    if (hadSenders &&
        (kWaitQDeq(&mboxPtr->waitingSenders, &senderPtr) == RK_ERR_SUCCESS))
    {
        kMailboxCopy_(mboxPtr->bufPtr, (VOID const *)senderPtr->timeoutNode.waitInfo,
                      mboxPtr->mesgWords);
    }
    else
        mboxPtr->full = RK_FALSE;

    if ((mboxPtr->owner != NULL) && (hadSenders == RK_TRUE))
        kTaskUpdateEffectivePrioChain(mboxPtr->owner);

    RK_ERR const err = (senderPtr == NULL) ? RK_ERR_SUCCESS : kMailboxWake_(senderPtr);
    kTraceRecordObject(mboxPtr, RK_TRACE_OP_RECV, err, mboxPtr->full);
    if (err == RK_ERR_SUCCESS)
        kMailboxNotify_(mboxPtr, mboxPtr->recvNotifyCbk,
                        (senderPtr != NULL) ? mboxPtr->sendNotifyCbk : NULL);
    return (err);
}

RK_ERR kMailboxSend(RK_MAILBOX *const mboxPtr, VOID const *const mesgPtr,
                    RK_TICK const timeout)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err;
#if (RK_CONF_ERR_CHECK == ON)
    err = kMailboxCheckTransfer_(mboxPtr, mesgPtr, timeout);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (kMailboxResult_(err));
    }
#endif
    if (mboxPtr->full == RK_FALSE)
    {
        err = kMailboxDeposit_(mboxPtr, mesgPtr, RK_TRACE_OP_SEND);
        RK_CR_EXIT
        return (err);
    }
    if (timeout == RK_NO_WAIT)
    {
        RK_CR_EXIT
        return (RK_ERR_BUFFER_FULL);
    }
#if (RK_CONF_ERR_CHECK == ON)
    if ((RK_crState != 0U) || (mboxPtr->owner == RK_gRunPtr))
    {
        RK_CR_EXIT
        return (RK_ERR_TASK_INVALID_ST);
    }
#endif
    err = kMailboxQueueWait_(mboxPtr, &mboxPtr->waitingSenders, mesgPtr, timeout, RK_SENDING);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }
    if (mboxPtr->owner != NULL)
        kTaskUpdateEffectivePrioChain(mboxPtr->owner);
    kTraceRecordObject(mboxPtr, RK_TRACE_OP_SEND_BLOCK, RK_ERR_SUCCESS,
                       mboxPtr->waitingSenders.size);
    kPendCtxSwtch();
    RK_CR_EXIT
    RK_CR_ENTER
    err = kMailboxWaitResult_();
    RK_CR_EXIT
    return (err);
}

RK_ERR kMailboxRecv(RK_MAILBOX *const mboxPtr, VOID *const mesgPtr,
                    RK_TICK const timeout)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err;
#if (RK_CONF_ERR_CHECK == ON)
    err = kMailboxCheckTransfer_(mboxPtr, mesgPtr, timeout);
    if ((err == RK_ERR_SUCCESS) && (mboxPtr->owner != NULL) &&
        (kIsISR() || (mboxPtr->owner != RK_gRunPtr)))
        err = RK_ERR_NOT_OWNER;
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (kMailboxResult_(err));
    }
#endif
    if (mboxPtr->full == RK_TRUE)
    {
        err = kMailboxTake_(mboxPtr, mesgPtr);
        RK_CR_EXIT
        return (err);
    }
    if (timeout == RK_NO_WAIT)
    {
        RK_CR_EXIT
        return (RK_ERR_BUFFER_EMPTY);
    }
#if (RK_CONF_ERR_CHECK == ON)
    if (RK_crState != 0U)
    {
        RK_CR_EXIT
        return (RK_ERR_TASK_INVALID_ST);
    }
#endif
    err = kMailboxQueueWait_(mboxPtr, &mboxPtr->waitingReceivers, mesgPtr, timeout,
                             RK_RECEIVING);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }
    kTraceRecordObject(mboxPtr, RK_TRACE_OP_RECV_BLOCK, RK_ERR_SUCCESS,
                       mboxPtr->waitingReceivers.size);
    kPendCtxSwtch();
    RK_CR_EXIT
    RK_CR_ENTER
    err = kMailboxWaitResult_();
    RK_CR_EXIT
    return (err);
}

RK_ERR kMailboxOverwrite(RK_MAILBOX *const mboxPtr, VOID const *const mesgPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    RK_ERR const checkErr = kMailboxCheckTransfer_(mboxPtr, mesgPtr, RK_NO_WAIT);
    if (checkErr != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (kMailboxResult_(checkErr));
    }
#endif
    RK_ERR const err = kMailboxDeposit_(mboxPtr, mesgPtr, RK_TRACE_OP_OVERWRITE);
    RK_CR_EXIT
    return (err);
}

RK_ERR kMailboxPeek(RK_MAILBOX const *const mboxPtr, VOID *const mesgPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    RK_ERR const checkErr = kMailboxCheckTransfer_(mboxPtr, mesgPtr, RK_NO_WAIT);
    if (checkErr != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (kMailboxResult_(checkErr));
    }
#endif
    RK_ERR err = RK_ERR_SUCCESS;
    if (mboxPtr->full == RK_TRUE)
        kMailboxCopy_(mesgPtr, mboxPtr->bufPtr, mboxPtr->mesgWords);
    else
        err = RK_ERR_BUFFER_EMPTY;
    kTraceRecordObject((VOID *)mboxPtr, RK_TRACE_OP_PEEK, err, mboxPtr->full);
    RK_CR_EXIT
    return (err);
}

#endif /* RK_CONF_MAILBOX */
