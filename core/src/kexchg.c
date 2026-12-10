/* SPDX-License-Identifier: Apache-2.0 */
#define RK_SOURCE_CODE
#include <kapi.h>
#include <kstring.h>
#include <ktrace.h>

#if (RK_CONF_EXCHG == ON)
static RK_ERR kExchangeCheckObject_(RK_EXCHANGE const *const kobj)
{
    if (kobj == NULL)
        return (RK_ERR_OBJ_NULL);
    if (kobj->objID == RK_INVALID_KOBJ)
        return (RK_ERR_OBJ_NOT_INIT);
    if (kobj->objID != RK_EXCHG_KOBJ_ID)
        return (RK_ERR_INVALID_OBJ);
    return (RK_ERR_SUCCESS);
}

static RK_ERR kExchangeCheck_(RK_EXCHANGE const *const kobj,
                              VOID const *const bufferPtr, RK_TICK const timeout)
{
    RK_ERR const err = kExchangeCheckObject_(kobj);
    if (err != RK_ERR_SUCCESS)
        return (err);
    if (bufferPtr == NULL)
        return (RK_ERR_OBJ_NULL);
    if (K_BLOCKING_ON_ISR(timeout))
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    if ((timeout != RK_WAIT_FOREVER) && (timeout > RK_MAX_PERIOD))
        return (RK_ERR_INVALID_TIMEOUT);
    return (RK_ERR_SUCCESS);
}

static VOID kExchangeDisarm_(RK_TCB *const taskPtr)
{
    if (kTimeoutNodeIsArmed(&taskPtr->timeoutNode) == RK_TRUE)
    {
        RK_ERR const err = kTimeoutNodeDisarm(&taskPtr->timeoutNode);
        K_ASSERT(err == RK_ERR_SUCCESS);
    }
}

static RK_ERR kExchangeWake_(RK_EXCHANGE *const kobj,
                             RK_TCBQ *const waitQueuePtr)
{
    if (waitQueuePtr->size == 0UL)
        return (RK_ERR_SUCCESS);

    RK_TCB *taskPtr = NULL;
    RK_ERR err = kWaitQDeq(waitQueuePtr, &taskPtr);
    if (err != RK_ERR_SUCCESS)
        return (err);

    err = kReadySwtch(taskPtr);
    if ((err != RK_ERR_SUCCESS) && (err != RK_ERR_RESCHED_PENDING) &&
        (err != RK_ERR_RESCHED_NOT_NEEDED))
    {
        RK_ERR const requeueErr = kWaitQEnqByPrio(waitQueuePtr, taskPtr);
        K_ASSERT(requeueErr == RK_ERR_SUCCESS);
        return (err);
    }

    kExchangeDisarm_(taskPtr);
    taskPtr->timeoutNode.waitInfo = RK_EXCHG_WOKEN;
    kTraceRecordObject(kobj, RK_TRACE_OP_WAKE, RK_ERR_SUCCESS,
                       waitQueuePtr->size);
    return (RK_ERR_SUCCESS);
}

/* Returns with the caller's critical section held, including after a wait. */
static RK_ERR kExchangeWait_(RK_EXCHANGE *const kobj, RK_BOOL const waitForFull,
                             RK_TICK const timeout, RK_TRACE_OP const blockOp,
                             unsigned *const crStatePtr)
{
    if (kobj->full == waitForFull)
        return (RK_ERR_SUCCESS);
    if (timeout == RK_NO_WAIT)
        return ((waitForFull == RK_TRUE) ? RK_ERR_BUFFER_EMPTY
                                         : RK_ERR_BUFFER_FULL);

    RK_TCB *const taskPtr = RK_gRunPtr;
    if ((taskPtr == NULL) || (taskPtr->status != RK_RUNNING) ||
        (*crStatePtr != 0U) || (RK_gSchLock != 0U))
        return (RK_ERR_TASK_INVALID_ST);

    RK_TCBQ *const waitQueuePtr = (waitForFull == RK_TRUE) ?
                                  &kobj->waitingReceivers : &kobj->waitingSenders;
    RK_TICK const deadline = K_TICK_ADD(kTickGet(), timeout);
    do
    {
        if (timeout != RK_WAIT_FOREVER)
        {
            taskPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
            RK_ERR const err = kTimeoutNodeAddUntil(&taskPtr->timeoutNode,
                                                    timeout, deadline);
            if (err != RK_ERR_SUCCESS)
            {
                kTimeoutNodeReset(&taskPtr->timeoutNode);
                return (err);
            }
        }

        RK_ERR const err = kWaitQEnqByPrio(waitQueuePtr, taskPtr);
        if (err != RK_ERR_SUCCESS)
        {
            kExchangeDisarm_(taskPtr);
            return (err);
        }

        taskPtr->status = RK_PENDING_MAIL;
        kTraceRecordObject(kobj, blockOp, RK_ERR_SUCCESS, waitQueuePtr->size);
        kPendCtxSwtch();
        kExitCR(*crStatePtr);
        *crStatePtr = kEnterCR();

        if (taskPtr->timeOut == RK_TRUE)
        {
            taskPtr->timeOut = RK_FALSE;
            return (RK_ERR_TIMEOUT);
        }

        K_ASSERT(taskPtr->timeoutNode.waitInfo == RK_EXCHG_WOKEN);
        taskPtr->timeoutNode.waitInfo = 0U;
    } while (kobj->full != waitForFull);

    return (RK_ERR_SUCCESS);
}

RK_ERR kExchangeInit(RK_EXCHANGE *const kobj, VOID *const bufPtr,
                     ULONG const mesgWords)
{
    RK_CR_AREA
    RK_CR_ENTER
    if ((kobj == NULL) || (bufPtr == NULL))
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }
    if (kobj->objID != RK_INVALID_KOBJ)
    {
        RK_CR_EXIT
        return ((kobj->objID == RK_EXCHG_KOBJ_ID) ?
                RK_ERR_OBJ_DOUBLE_INIT : RK_ERR_INVALID_OBJ);
    }
    if ((mesgWords != 1UL) && (mesgWords != 2UL) &&
        (mesgWords != 4UL) && (mesgWords != 8UL))
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_MSG_SIZE);
    }
    if (((UINTPTR)bufPtr % RK_WORD_SIZE) != 0UL)
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    RK_ERR err = kTCBQInit(&kobj->waitingReceivers);
    if (err == RK_ERR_SUCCESS)
        err = kTCBQInit(&kobj->waitingSenders);
    if (err == RK_ERR_SUCCESS)
    {
        kobj->bufferPtr = bufPtr;
        kobj->mesgBytes = mesgWords * RK_WORD_SIZE;
        kobj->full = RK_FALSE;
        kobj->postCbk = NULL;
        kobj->pendCbk = NULL;
        kobj->callbackContext = NULL;
        kobj->objID = RK_EXCHG_KOBJ_ID;
#if (RK_CONF_TRACE == ON)
        kobj->objName[0] = '\0';
        kTraceRegisterObject(kobj, RK_EXCHG_KOBJ_ID);
#endif
    }
    RK_CR_EXIT
    return (err);
}

RK_ERR kExchangeInstallCallbacks(RK_EXCHANGE *const kobj,
                                 RK_EXCHANGE_CALLBACK const postCbk,
                                 RK_EXCHANGE_CALLBACK const pendCbk,
                                 VOID *const context)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR const err = kExchangeCheckObject_(kobj);
    if (err == RK_ERR_SUCCESS)
    {
        kobj->postCbk = postCbk;
        kobj->pendCbk = pendCbk;
        kobj->callbackContext = context;
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR kExchangePost_(RK_EXCHANGE *const kobj, VOID const *const sendPtr,
                             RK_TICK const timeout, RK_BOOL const overwrite)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = kExchangeCheck_(kobj, sendPtr, timeout);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }
    if (overwrite == RK_FALSE)
        err = kExchangeWait_(kobj, RK_FALSE, timeout, RK_TRACE_OP_POST_BLOCK,
                             &RK_crState);

    if ((err == RK_ERR_SUCCESS) && (kobj->full == RK_FALSE))
        err = kExchangeWake_(kobj, &kobj->waitingReceivers);

    if (err == RK_ERR_SUCCESS)
    {
        RK_MEMCPY(kobj->bufferPtr, sendPtr, kobj->mesgBytes);
        kobj->full = RK_TRUE;
    }
    RK_TRACE_OP const op = (overwrite == RK_TRUE) ? RK_TRACE_OP_OVERWRITE
                                                  : RK_TRACE_OP_POST;
    kTraceRecordObject(kobj, (err == RK_ERR_TIMEOUT) ? RK_TRACE_OP_TIMEOUT : op,
                       err, (ULONG)kobj->full);
    if ((err == RK_ERR_SUCCESS) && (overwrite == RK_FALSE) &&
        (kobj->postCbk != NULL))
        kobj->postCbk(kobj, sendPtr, kobj->callbackContext);
    RK_CR_EXIT
    return (err);
}

RK_ERR kExchangePost(RK_EXCHANGE *const kobj, VOID const *const sendPtr,
                     RK_TICK const timeout)
{
    return (kExchangePost_(kobj, sendPtr, timeout, RK_FALSE));
}

RK_ERR kExchangeOverwrite(RK_EXCHANGE *const kobj, VOID const *const sendPtr)
{
    return (kExchangePost_(kobj, sendPtr, RK_NO_WAIT, RK_TRUE));
}

RK_ERR kExchangePend(RK_EXCHANGE *const kobj, VOID *const recvPtr,
                     RK_TICK const timeout)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = kExchangeCheck_(kobj, recvPtr, timeout);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }
    err = kExchangeWait_(kobj, RK_TRUE, timeout, RK_TRACE_OP_PEND_BLOCK,
                         &RK_crState);
    if (err == RK_ERR_SUCCESS)
        err = kExchangeWake_(kobj, &kobj->waitingSenders);

    if (err == RK_ERR_SUCCESS)
    {
        RK_MEMCPY(recvPtr, kobj->bufferPtr, kobj->mesgBytes);
        kobj->full = RK_FALSE;
    }
    kTraceRecordObject(kobj, (err == RK_ERR_TIMEOUT) ? RK_TRACE_OP_TIMEOUT
                                                     : RK_TRACE_OP_PEND,
                       err, (ULONG)kobj->full);
    if ((err == RK_ERR_SUCCESS) && (kobj->pendCbk != NULL))
        kobj->pendCbk(kobj, recvPtr, kobj->callbackContext);
    RK_CR_EXIT
    return (err);
}

RK_ERR kExchangePeek(RK_EXCHANGE *const kobj, VOID *const recvPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = kExchangeCheck_(kobj, recvPtr, RK_NO_WAIT);
    if (err == RK_ERR_SUCCESS)
    {
        if (kobj->full == RK_TRUE)
            RK_MEMCPY(recvPtr, kobj->bufferPtr, kobj->mesgBytes);
        else
            err = RK_ERR_BUFFER_EMPTY;

        kTraceRecordObject(kobj, RK_TRACE_OP_PEEK, err, (ULONG)kobj->full);
    }
    RK_CR_EXIT
    return (err);
}
#endif /* RK_CONF_EXCHG */
