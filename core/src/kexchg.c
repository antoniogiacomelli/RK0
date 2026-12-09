/* SPDX-License-Identifier: Apache-2.0 */
#define RK_SOURCE_CODE
#include <kapi.h>

#if (RK_CONF_EXCHG == ON)
static RK_ERR kExchangeCheck_(RK_EXCHANGE const *const kobj)
{
    if (kobj == NULL)
        return (RK_ERR_OBJ_NULL);
    if (kobj->objID == RK_INVALID_KOBJ)
        return (RK_ERR_OBJ_NOT_INIT);
    if (kobj->objID != RK_EXCHG_KOBJ_ID)
        return (RK_ERR_INVALID_OBJ);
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

static RK_ERR kExchangeDeliver_(RK_EXCHANGE *const kobj, VOID *const mailPtr)
{
    RK_TCB *receiverPtr = NULL;
    RK_ERR err = kWaitQDeq(&kobj->waitingReceivers, &receiverPtr);
    if (err != RK_ERR_SUCCESS)
        return (err);

    VOID *volatile *const deliveryPPtr =
        (VOID *volatile *)receiverPtr->timeoutNode.waitInfo;
    K_ASSERT(deliveryPPtr != NULL);

    /* The receiver can run only after the critical section exits. */
    err = kReadySwtch(receiverPtr);
    if ((err != RK_ERR_SUCCESS) && (err != RK_ERR_RESCHED_PENDING) &&
        (err != RK_ERR_RESCHED_NOT_NEEDED))
    {
        RK_ERR const requeueErr = kWaitQEnqByPrio(&kobj->waitingReceivers,
                                                 receiverPtr);
        K_ASSERT(requeueErr == RK_ERR_SUCCESS);
        return (err);
    }

    kExchangeDisarm_(receiverPtr);
    *deliveryPPtr = mailPtr;
    receiverPtr->timeoutNode.waitInfo = RK_EXCHG_DELIVERED;
    return (RK_ERR_SUCCESS);
}

RK_ERR kExchangeInit(RK_EXCHANGE *const kobj, VOID *const mailPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (kobj == NULL)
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

    RK_ERR const err = kTCBQInit(&kobj->waitingReceivers);
    if (err == RK_ERR_SUCCESS)
    {
        kobj->mailPtr = mailPtr;
        kobj->objID = RK_EXCHG_KOBJ_ID;
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR kExchangePost_(RK_EXCHANGE *const kobj, VOID *const mailPtr,
                             VOID **const displacedPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = kExchangeCheck_(kobj);
    if ((err == RK_ERR_SUCCESS) && (mailPtr == NULL))
        err = RK_ERR_OBJ_NULL;
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }

    VOID *const previousPtr = kobj->mailPtr;
    if ((previousPtr != NULL) && (displacedPtr == NULL))
        err = RK_ERR_BUFFER_FULL;
    else if (kobj->waitingReceivers.size != 0UL)
        err = kExchangeDeliver_(kobj, mailPtr);
    else
        kobj->mailPtr = mailPtr;

    if ((err == RK_ERR_SUCCESS) && (displacedPtr != NULL))
        *displacedPtr = (previousPtr == mailPtr) ? NULL : previousPtr;
    RK_CR_EXIT
    return (err);
}

RK_ERR kExchangePost(RK_EXCHANGE *const kobj, VOID *const mailPtr)
{
    return (kExchangePost_(kobj, mailPtr, NULL));
}

RK_ERR kExchangeOverwrite(RK_EXCHANGE *const kobj, VOID *const mailPtr,
                          VOID **const displacedPtr)
{
    if (displacedPtr == NULL)
        return (RK_ERR_OBJ_NULL);
    return (kExchangePost_(kobj, mailPtr, displacedPtr));
}

RK_ERR kExchangePend(RK_EXCHANGE *const kobj, VOID **const mailPPtr,
                     RK_TICK const timeout)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = kExchangeCheck_(kobj);
    if ((err == RK_ERR_SUCCESS) && (mailPPtr == NULL))
        err = RK_ERR_OBJ_NULL;
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }
    if (K_BLOCKING_ON_ISR(timeout))
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }
    if ((timeout != RK_WAIT_FOREVER) && (timeout > RK_MAX_PERIOD))
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_TIMEOUT);
    }

    if (kobj->mailPtr != NULL)
    {
        *mailPPtr = kobj->mailPtr;
        kobj->mailPtr = NULL;
        RK_CR_EXIT
        return (RK_ERR_SUCCESS);
    }
    if (timeout == RK_NO_WAIT)
    {
        RK_CR_EXIT
        return (RK_ERR_BUFFER_EMPTY);
    }

    RK_TCB *const taskPtr = RK_gRunPtr;
    if ((taskPtr == NULL) || (taskPtr->status != RK_RUNNING) ||
        (RK_crState != 0U) || (RK_gSchLock != 0U))
    {
        RK_CR_EXIT
        return (RK_ERR_TASK_INVALID_ST);
    }
    if (timeout != RK_WAIT_FOREVER)
    {
        taskPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
        err = kTimeoutNodeAdd(&taskPtr->timeoutNode, timeout);
        if (err != RK_ERR_SUCCESS)
        {
            kTimeoutNodeReset(&taskPtr->timeoutNode);
            RK_CR_EXIT
            return (err);
        }
    }
    err = kWaitQEnqByPrio(&kobj->waitingReceivers, taskPtr);
    if (err != RK_ERR_SUCCESS)
    {
        kExchangeDisarm_(taskPtr);
        RK_CR_EXIT
        return (err);
    }

    /* A post writes this result while the receiver's frame is suspended. */
    VOID *volatile deliveredPtr = NULL;
    taskPtr->timeoutNode.waitInfo = (UINTPTR)&deliveredPtr;
    taskPtr->status = RK_PENDING_MAIL;
    kPendCtxSwtch();
    RK_CR_EXIT
    RK_CR_ENTER
    if (taskPtr->timeOut == RK_TRUE)
    {
        taskPtr->timeOut = RK_FALSE;
        RK_CR_EXIT
        return (RK_ERR_TIMEOUT);
    }

    K_ASSERT(taskPtr->timeoutNode.waitInfo == RK_EXCHG_DELIVERED);
    K_ASSERT(deliveredPtr != NULL);
    *mailPPtr = deliveredPtr;
    taskPtr->timeoutNode.waitInfo = 0U;
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
#endif /* RK_CONF_EXCHG */
