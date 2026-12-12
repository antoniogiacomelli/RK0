/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/** (C) 2026 Antonio Giacomelli <dev@kernel0.org>                             */
/**                                                                           */
/** VERSION: V0.93.1                                                          */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* COMPONENT: EXCHANGE MAILBOX                                                */
/******************************************************************************/

/*
    The Exchange Mailbox imitates the Executives from the 80's which
    instead of using a global with mmutex-semaphores, you would just get
    a 1-word global  post/pend on it. post is non-blocking and opt. ovwrting
    and behind the kernel would do the trick to guarantee
    a receiving waiting queue and mutual exclusion.
    This is awfuly nice. Like ... Kenny G

*/


#define RK_SOURCE_CODE

#include <kapi.h>

#if (RK_CONF_EXCHANGE == ON)

struct exchangeWait
{
    volatile ULONG *wordPtr;
    ULONG *valuePtr;
};

/* buckets */
static RK_TCBQ exchangeBuckets[RK_NTHREADS];

/*  interrupts masked so a bucket can be initialised on first use. */
static RK_TCBQ *kExchangeBucket_(volatile ULONG const *const wordPtr)
{  /*BIRD IS THE WORD*/    /*BIRD*/        /*BIRD+1*/
/* bytes per word   [ 16 | 17 | 18 | 19   ] [ 20 | 21 | 22 | 23   ]  */
/* 4 bytes increases a bird by 1*/
    UINTPTR const wordAddress = (UINTPTR)wordPtr / RK_WORD_SIZE;
    RK_TCBQ *const bucketPtr = &exchangeBuckets[wordAddress % RK_NTHREADS];
    if (bucketPtr->listDummy.nextPtr == NULL)
        kTCBQInit(bucketPtr);
    return (bucketPtr);
}

/*didnt ya know that bird is da word?*/

/* a post searches only the bucket selected by the birds's addr */
RK_ERR kExchangePost(volatile ULONG *const wordPtr, ULONG const value)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (wordPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        return (RK_ERR_OBJ_NULL);
    }
    if ((value == 0UL) || (((UINTPTR)wordPtr % RK_WORD_SIZE) != 0UL))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        return (RK_ERR_INVALID_PARAM);
    }
#endif

    RK_CR_AREA
    RK_CR_ENTER
    if (*wordPtr != 0UL)
    {
        RK_CR_EXIT
        return (RK_ERR_BUFFER_FULL);
    }

    RK_TCBQ *const bucketPtr = kExchangeBucket_(wordPtr);
    RK_NODE const *const endPtr = &bucketPtr->listDummy;
    for (RK_NODE const *nodePtr = endPtr->nextPtr; nodePtr != endPtr;
         nodePtr = nodePtr->nextPtr)
    {
        RK_TCB *const taskPtr = K_GET_TCB_ADDR(nodePtr);
        struct exchangeWait const *const waitPtr =
            (struct exchangeWait const *)taskPtr->timeoutNode.waitInfo;
        if (waitPtr->wordPtr == wordPtr)
        {
            RK_ERR const err = kWaitQRemove(bucketPtr, taskPtr);
            if (err == RK_ERR_SUCCESS)
            {
                if (kTimeoutNodeIsArmed(&taskPtr->timeoutNode) == RK_TRUE)
                {
                    RK_ERR const disarmErr = kTimeoutNodeDisarm(&taskPtr->timeoutNode);
                    K_ASSERT(disarmErr == RK_ERR_SUCCESS);
                }
                taskPtr->timeoutNode.waitInfo = 0U;
                *waitPtr->valuePtr = value;
                kReadySwtch(taskPtr);
            }
            RK_CR_EXIT
            return (err);
        }
    }
/*bir-bir-bir ---- bird is tha word --- bir bir bir */
    *wordPtr = value;
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
RK_ERR kExchangePend(volatile ULONG *const wordPtr, ULONG *const valuePtr,
                    RK_TICK const timeout)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((wordPtr == NULL) || (valuePtr == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        return (RK_ERR_OBJ_NULL);
    }
    if ((wordPtr == valuePtr) || (((UINTPTR)wordPtr % RK_WORD_SIZE) != 0UL) ||
        (((UINTPTR)valuePtr % RK_WORD_SIZE) != 0UL))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        return (RK_ERR_INVALID_PARAM);
    }
    if (K_BLOCKING_ON_ISR(timeout))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }
    if ((timeout != RK_WAIT_FOREVER) && (timeout > RK_MAX_PERIOD))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_TIMEOUT);
        return (RK_ERR_INVALID_TIMEOUT);
    }
#endif

    RK_CR_AREA
    RK_CR_ENTER
    ULONG const value = *wordPtr;
    if (value != 0UL)
    {
        *wordPtr = 0UL;
        *valuePtr = value;
        RK_CR_EXIT
        return (RK_ERR_SUCCESS);
    }
    if (timeout == RK_NO_WAIT)
    {
        RK_CR_EXIT
        return (RK_ERR_BUFFER_EMPTY);
    }

    RK_TCB *const taskPtr = RK_gRunPtr;
#if (RK_CONF_ERR_CHECK == ON)
    if ((taskPtr == NULL) || (taskPtr->status != RK_RUNNING) ||
        (RK_crState != 0U) || (RK_gSchLock != 0U))
    {
        RK_CR_EXIT
        K_ERR_HANDLER(RK_FAULT_TASK_INVALID_STATE);
        return (RK_ERR_TASK_INVALID_ST);
    }
#endif

    RK_TCBQ *const bucketPtr = kExchangeBucket_(wordPtr);
    RK_ERR err = kWaitQEnqByPrio(bucketPtr, taskPtr);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }
    if (timeout != RK_WAIT_FOREVER)
    {
        taskPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;
        err = kTimeoutNodeAdd(&taskPtr->timeoutNode, timeout);
        if (err != RK_ERR_SUCCESS)
        {
            kWaitQRemove(bucketPtr, taskPtr);
            kTimeoutNodeReset(&taskPtr->timeoutNode);
            RK_CR_EXIT
            return (err);
        }
    }

    /* The wait record lives on this stack until the call resumes. */
    struct exchangeWait const wait = {wordPtr, valuePtr};
    taskPtr->timeoutNode.waitInfo = (UINTPTR)&wait;
    taskPtr->status = RK_PENDING_EXCHANGE;
    kPendCtxSwtch();
    RK_CR_EXIT

    RK_CR_ENTER
    if (taskPtr->timeOut == RK_TRUE)
    {
        taskPtr->timeOut = RK_FALSE;
        err = RK_ERR_TIMEOUT;
    }
    RK_CR_EXIT
    return (err);
}
#endif /* RK_CONF_EXCHANGE */
