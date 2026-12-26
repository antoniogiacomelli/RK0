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
/* COMPONENT: TIMER                                                           */
/******************************************************************************/

#define RK_SOURCE_CODE
#include "ktimer.h"
#include <kchannel.h>
#include <ksch.h>
#include <ktrace.h>

/******************************************************************************
 * GLOBAL TICK RETURN
 *****************************************************************************/

ULONG RK_gSysTickInterval = 0;


/*
RK_gTimeOutListHeadPtr are tasks waiting for a condition other than an applica_
tion timer expired

RK_gTimerListHeadPtr are the callout timer countdown (apptimer)

 Both are delta-lists, so the head is checked
 When the head becomes due, SysTick may leave it linked for deferred
processing. Further ticks accumulate in pendingTimeoutTicks. A node is
logically due as soon as the sum of deltas from the head through that
 node is less than or equal to pendingTimeoutTicks. This keeps later
 deadlines accurate even when PostProc runs late.
*/


static RK_TICK pendingTimeoutTicks; /* solely for the timeout list */


RK_TICK kTickGet(void)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_TICK ret = (RK_gRunTime.globalTick);
    RK_CR_EXIT
    return (ret);
}

RK_TICK kTickGetMs(VOID)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_TICK ret = 0UL;
    if (RK_gSysTickInterval != 0)
    {
        ret = (RK_gRunTime.globalTick * RK_gSysTickInterval);
    }
    else
    {
        K_PANIC("System tick interval not set");
    }
    RK_CR_EXIT
    return (ret);
}

/* listRefPtr identifies the owning list until the node is removed.
a due node can therefore remain armed while awaiting deferred expiry. */
RK_BOOL kTimeoutNodeIsArmed(RK_TIMEOUT_NODE const *node)
{
    return (((node != NULL) && (node->listRefPtr != NULL)) ? RK_TRUE
                                                           : RK_FALSE);
}

/* clean list */
VOID kTimeoutNodeReset(RK_TIMEOUT_NODE *node)
{
    if (node == NULL)
    {
        return;
    }

    node->nextPtr = NULL;
    node->prevPtr = NULL;
    node->listRefPtr = NULL;
    node->timeoutType = 0U;
    node->timeout = 0UL;
    node->dtick = 0UL;
    node->waitInfo = 0U;
}

/* cancel an activated node */
RK_ERR kTimeoutNodeDisarm(RK_TIMEOUT_NODE *node)
{
    RK_ERR err = kRemoveTimeoutNode(node);

    if (err != RK_ERR_SUCCESS)
    {
        K_PANIC("Timeout handling critical failure");
        kTimeoutNodeReset(node);
        return (err);
    }

    kTimeoutNodeReset(node);
    return (RK_ERR_SUCCESS);
}

#if (RK_CONF_BUSY_DELAY == ON)
RK_ERR kDelay(RK_TICK const ticks)
{

#if (RK_CONF_ERR_CHECK == ON)
    if (kIsISR())
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }
    if (ticks > RK_MAX_PERIOD)
    {

        K_ERR_HANDLER(RK_ERR_INVALID_PARAM);
        return (RK_ERR_INVALID_PARAM);
    }
#endif

    RK_TICK remaining = ticks;
    RK_TICK lastObservedTick = kTickGet();


    while (remaining > 0UL)
    {
        RK_TICK now = kTickGet();
        if (now == lastObservedTick)
        {
            continue;
        }

        /*
         * emulates CPU workload. Count one unit per observed tick
         * change
         */
        lastObservedTick = now;

        RK_COMPILER_BARRIER

        --remaining;
    }

    return (RK_ERR_SUCCESS);
}
#endif

#if (RK_CONF_CALLOUT_TIMER == ON)

/******************************************************************************
 * CALLOUT TIMERS
 *****************************************************************************/
/* arm a callout timer at its initial phase plus its period and record its
 NEXT deadline. */
static inline RK_ERR kTimerListAdd_(RK_TIMER *kobj, RK_TICK phase,
                                    RK_TICK countTicks, RK_TIMER_CALLOUT funPtr,
                                    VOID *argsPtr, RK_OPTION reload)
{
    RK_TICK const initialDelay = phase + countTicks;

    kobj->timeoutNode.dtick = initialDelay;
    kobj->timeoutNode.timeout = initialDelay;
    kobj->timeoutNode.timeoutType = RK_TIMEOUT_CALL;
    kobj->funPtr = funPtr;
    kobj->argsPtr = argsPtr;
    kobj->reload = reload;
    kobj->phase = phase;
    kobj->period = countTicks;
    kobj->nextTime = K_TICK_ADD(kTickGet(), phase + countTicks);
    return (kTimeoutNodeAdd(&kobj->timeoutNode, initialDelay));
}

RK_ERR kTimerInit(RK_TIMER *const kobj, RK_TICK const phase,
                  RK_TICK const countTicks, RK_TIMER_CALLOUT const funPtr,
                  VOID *const argsPtr, RK_OPTION const reload)
{
    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)

    if ((kobj == NULL) || (funPtr == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }
    if (kobj->init == RK_TRUE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_DOUBLE_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_DOUBLE_INIT);
    }

    if ((countTicks == 0UL) || (countTicks > RK_MAX_PERIOD) ||
        (phase > RK_MAX_PERIOD) ||
        (phase > (RK_MAX_PERIOD - countTicks)) ||
        ((reload != RK_TIMER_ONESHOT) && (reload != RK_TIMER_RELOAD)))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

#endif

    if ((countTicks == 0UL) || (countTicks > RK_MAX_PERIOD) ||
        (phase > RK_MAX_PERIOD) ||
        (phase > (RK_MAX_PERIOD - countTicks)) ||
        ((reload != RK_TIMER_ONESHOT) && (reload != RK_TIMER_RELOAD)))
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    RK_ERR err =
        kTimerListAdd_(kobj, phase, countTicks, funPtr, argsPtr, reload);
    if (err == 0)
    {
        kobj->init = RK_TRUE;
        kobj->objID = RK_TIMER_KOBJ_ID;
        kobj->objName[0] = '\0';
        kTraceRegisterObject(kobj, RK_TIMER_KOBJ_ID);
    }
    RK_CR_EXIT
    return (err);
}

/* REarm a periodic callout using the delay to the NEXT
deadline calculated  by PostProc after the callback  */
VOID kTimerReload(RK_TIMER *kobj, RK_TICK delay)
{
    kobj->timeoutNode.timeoutType = RK_TIMEOUT_CALL;
    RK_ERR err = kTimeoutNodeAdd(&kobj->timeoutNode, delay);
    K_ASSERT(err == RK_ERR_SUCCESS);
    kTraceRecordObject(kobj, RK_TRACE_OP_RELOAD, err, delay);
}

/* remove a due callout node before PostProc invokes its callback. */
VOID kRemoveTimerNode(RK_TIMEOUT_NODE *node)
{
    RK_ERR err = kTimeoutNodeDisarm(node);
    K_ASSERT(err == RK_ERR_SUCCESS);
}

RK_ERR kTimerCancel(RK_TIMER *const kobj)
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
    if ((kobj->objID != RK_TIMER_KOBJ_ID) || (kobj->init != RK_TRUE))
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }
#endif

    RK_TIMEOUT_NODE *node = (RK_TIMEOUT_NODE *)&kobj->timeoutNode;
    RK_ERR err = RK_ERR_SUCCESS;
    if (kTimeoutNodeIsArmed(node) == RK_TRUE)
    {
        err = kTimeoutNodeDisarm(node);
    }
    kTraceRecordObject(kobj, RK_TRACE_OP_CANCEL, err, 0UL);

    RK_CR_EXIT
    return (err);
}
#endif
/*******************************************************************************
 * SLEEP TIMER AND BLOCKING TIME-OUT
 ******************************************************************************/
/* timeout insertion and transition to a sleeping
 state take place in the same critical section. */
RK_ERR kSleepDelay(RK_TICK ticks)
{
    RK_CR_AREA
    RK_CR_ENTER
#if (RK_CONF_ERR_CHECK == ON)
    if (kIsISR())
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }
    if (RK_gRunPtr->status != RK_RUNNING)
    {
        K_ERR_HANDLER(RK_FAULT_TASK_INVALID_STATE);
        RK_CR_EXIT
        return (RK_ERR_TASK_INVALID_ST);
    }
    if (ticks > RK_MAX_PERIOD)
    {
        RK_CR_EXIT
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        return (RK_ERR_INVALID_PARAM);
    }
#endif
    if (ticks == 0)
    {
        RK_CR_EXIT
        return (RK_ERR_TIMEOUT);
    }

    RK_TASK_SLEEP_TIMEOUT_SETUP

    RK_ERR err = kTimeoutNodeAdd(&RK_gRunPtr->timeoutNode, ticks);
    if (err != RK_ERR_SUCCESS)
    {
        kTimeoutNodeReset(&RK_gRunPtr->timeoutNode);
        RK_CR_EXIT
        return (err);
    }
    RK_TASK_STATUS_CHANGE(RK_SLEEPING_DELAY);
    kPendCtxSwtch();
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

#if (RK_CONF_SLEEP_RELEASE == ON)
/* end the current activation and sleep until the next release on the
 * scheduler-start phase grid, advancing past any elapsed releases. */
RK_ERR kSleepRelease(RK_TICK period)
{

    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)

    if (period == 0)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }
    if ((ULONG)(period) > RK_MAX_PERIOD)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    if (kIsISR())
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }
#endif

    if ((period == 0UL) || ((ULONG)(period) > RK_MAX_PERIOD))
    {
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

#if (RK_CONF_DYNAMIC_TASK == ON)
    /* reserved for static tasks as dynamic tasks dont have a common grid */
    if (kTaskIsDynamic(RK_gRunPtr) == RK_TRUE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }
#endif

    /* wakeTime initially refers to scheduler start,  later calls it
     holds the previous scheduled release, preserving the task's phase
     across variations in execution time and dispatch latency. gzuz */
    RK_TICK current = kTickGet();
    RK_TICK baseWake = RK_gRunPtr->wakeTime;
    RK_TICK elapsed = K_TICK_DELTA(current, baseWake);

    /* Choose the first release strictly after the current tick. */
    RK_TICK offsetFactor = ((elapsed / period) + 1);
    if (offsetFactor > 1)
    {
        RK_gRunPtr->overrunCount += 1U;
        kTraceRecordTaskOverrun(RK_TRACE_OVERRUN_RELEASE, period,
                                (elapsed - period),
                                (ULONG)(offsetFactor - 1U));
    }
    RK_TICK offset = (RK_TICK)(offsetFactor * period);
    RK_TICK nextWake = K_TICK_ADD(baseWake, offset);
    RK_TICK delay = 0;
    delay = K_TICK_DELTA(nextWake, current);
    if (delay == 0)
    {
#ifndef NDEBUG

        {
            K_PANIC("0 DELAY SLEEPRELEASE\r\n");
            RK_CR_EXIT
            return (RK_ERR_ERROR);
        }
#else
        {   /* not supposed to happen, if ever
             recover choosing the next period boundary from tick zero */
            RK_TICK rem = current - (current / period) * period;
            delay = (rem == 0UL) ? period : (period - rem);
            nextWake = K_TICK_ADD(current, delay);
        }
#endif
    }
    RK_gRunPtr->wakeTime = nextWake;
    RK_TASK_SLEEP_TIMEOUT_SETUP
    RK_ERR err = kTimeoutNodeAdd(&RK_gRunPtr->timeoutNode, delay);
    if (err != RK_ERR_SUCCESS)
    {
        kTimeoutNodeReset(&RK_gRunPtr->timeoutNode);
        RK_CR_EXIT
        return (err);
    }
    RK_TASK_STATUS_CHANGE(RK_SLEEPING_RELEASE);
    kPendCtxSwtch();
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
#endif

#if (RK_CONF_SLEEP_UNTIL == ON)

RK_ERR kSleepUntil(RK_TICK *lastTickPtr, RK_TICK const ticks)
{
    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)
    if (lastTickPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return RK_ERR_OBJ_NULL;
    }
    if (ticks > RK_MAX_PERIOD)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        RK_CR_EXIT
        return RK_ERR_INVALID_PARAM;
    }
    if (ticks == 0UL)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        RK_CR_EXIT
        return RK_ERR_INVALID_PARAM;
    }
    if (kIsISR())
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
        RK_CR_EXIT
        return RK_ERR_INVALID_ISR_PRIMITIVE;
    }
#endif

    if ((ticks == 0UL) || (ticks > RK_MAX_PERIOD))
    {
        RK_CR_EXIT
        return RK_ERR_INVALID_PARAM;
    }

    RK_TICK now = kTickGet();

    /* add to the absolute deadline, allowing for tick counter wrap. */
    *lastTickPtr = K_TICK_ADD(*lastTickPtr, ticks);

    /* A deadline at or before the current tick has already elapsed. */
    if (kTickIsElapsed(*lastTickPtr, now))
    {
        RK_gRunPtr->overrunCount += 1U;
        kTraceRecordTaskOverrun(RK_TRACE_OVERRUN_UNTIL, ticks,
                                K_TICK_DELTA(now, *lastTickPtr), 0UL);
        RK_CR_EXIT
        return (RK_ERR_ELAPSED_PERIOD);
    }

    RK_TICK remaining = K_TICK_DELTA(*lastTickPtr, now);
    RK_TASK_SLEEP_TIMEOUT_SETUP
    RK_ERR err = kTimeoutNodeAdd(&RK_gRunPtr->timeoutNode, remaining);
    if (err != RK_ERR_SUCCESS)
    {
        kTimeoutNodeReset(&RK_gRunPtr->timeoutNode);
        RK_CR_EXIT
        return (err);
    }
    RK_TASK_STATUS_CHANGE(RK_SLEEPING_UNTIL);
    kPendCtxSwtch();
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
#endif

/*
  delta list management:
  insert a delay relative to the list's current time base. Subtract the
  deltas of earlier nodes, then subtract the inserted delta from its
  successor to preserve every existing deadline. Equal deadlines have
  zero intervening deltas. */
static void kTimeoutListInsertDelta_(RK_TIMEOUT_NODE **headPtr,
                                     RK_TIMEOUT_NODE *node)
{
    RK_TIMEOUT_NODE *currPtr = *headPtr;
    RK_TIMEOUT_NODE *prevPtr = NULL;

    while (currPtr != NULL && currPtr->dtick < node->dtick)
    {
        node->dtick -= currPtr->dtick;
        prevPtr = currPtr;
        currPtr = currPtr->nextPtr;
    }

    /* Link the new node and transfer its share of the successor's delta. */
    node->nextPtr = currPtr;
    node->prevPtr = prevPtr;

    if (currPtr != NULL)
    {
        currPtr->dtick -= node->dtick;
        currPtr->prevPtr = node;
    }

    if (prevPtr != NULL)
    {
        prevPtr->nextPtr = node;
    }
    else
    {
        *headPtr = node;
    }
}

/* add accumulated ticks before inserting a new task timeout, so the new
  delay starts from the actual current tick. Reduce every elapsed deadline
  to a zero delta and apply the remainder to the first future deadline.

  due nodes remain linked for expiry processing. the caller holds the
  critical section throughout the traversal. */
static VOID kApplyPendingTimeoutTicks_(VOID)
{
    volatile RK_TIMEOUT_NODE *node = RK_gTimeOutListHeadPtr;
    while ((node != NULL) && (pendingTimeoutTicks != 0UL))
    {
        if (node->dtick > pendingTimeoutTicks)
        {
            node->dtick -= pendingTimeoutTicks;
            break;
        }
        pendingTimeoutTicks -= node->dtick;
        node->dtick = 0UL;
        node = node->nextPtr;
    }
    pendingTimeoutTicks = 0UL;
}

/* grab task-timeout or callout list for this node. */
RK_FORCE_INLINE static inline volatile RK_TIMEOUT_NODE **
kTimeoutNodeListRef_(RK_TIMEOUT_NODE *const node)
{
#if (RK_CONF_CALLOUT_TIMER == ON)
    if (node->timeoutType == RK_TIMEOUT_CALL)
    {
        return (&RK_gTimerListHeadPtr);
    }
#endif
    K_UNUSE(node);
    return (&RK_gTimeOutListHeadPtr);
}

/* arm timeout node. task's new
 wait starts with a clear timeout result.
 task callers hold the critical
 section through list insertion and the change to a blocked state. */
RK_ERR kTimeoutNodeAdd(RK_TIMEOUT_NODE *timeOutNode, RK_TICK timeout)
{
    if (timeout == 0)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_TIMEOUT);
#endif
        return (RK_ERR_INVALID_TIMEOUT);
    }
    if (timeout > RK_MAX_PERIOD)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_TIMEOUT);
#endif
        return (RK_ERR_INVALID_TIMEOUT);
    }
#if (RK_CONF_ERR_CHECK == ON)
    if (timeOutNode == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        return (RK_ERR_OBJ_NULL);
    }
#endif
    if (timeOutNode->timeoutType == 0U)
    {
        K_PANIC("Timeout handling critical failure");
        kTimeoutNodeReset(timeOutNode);
        return (RK_ERR_ERROR);
    }
    if (kTimeoutNodeIsArmed(timeOutNode) != RK_FALSE)
    {
        K_PANIC("Timeout handling critical failure");
        kRemoveTimeoutNode(timeOutNode);
        kTimeoutNodeReset(timeOutNode);
        return (RK_ERR_ERROR);
    }
    if (timeOutNode->timeoutType != RK_TIMEOUT_CALL)
    {
        if (RK_gRunPtr == NULL)
        {
#if (RK_CONF_ERR_CHECK == ON)
            K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
            return (RK_ERR_OBJ_NULL);
        }
        RK_gRunPtr->timeOut = RK_FALSE;
    }
    timeOutNode->timeout = timeout;
    timeOutNode->prevPtr = NULL;
    timeOutNode->nextPtr = NULL;
    timeOutNode->dtick = timeout;
    timeOutNode->listRefPtr = kTimeoutNodeListRef_(timeOutNode);

    if ((timeOutNode->listRefPtr == &RK_gTimeOutListHeadPtr) &&
        (pendingTimeoutTicks != 0UL))
    {
        kApplyPendingTimeoutTicks_();
    }
    kTimeoutListInsertDelta_((RK_TIMEOUT_NODE **)timeOutNode->listRefPtr,
                             timeOutNode);

    return (RK_ERR_SUCCESS);
}
/*
  retrying  a wait must retain the original deadline instead of restarting its budget.
 */
RK_ERR kTimeoutNodeAddUntil(RK_TIMEOUT_NODE *const node,
                            RK_TICK const timeout, RK_TICK const deadline)
{
    /* Preserve kTimeoutNodeAdd() validation before signed tick arithmetic. */
    if ((timeout == RK_NO_WAIT) || (timeout > RK_MAX_PERIOD))
    {
        return (kTimeoutNodeAdd(node, timeout));
    }

    RK_STICK const remaining = K_TICK_DIFF(deadline, kTickGet());
    if (remaining <= 0)
    {
        return (RK_ERR_TIMEOUT);
    }

    return (kTimeoutNodeAdd(node, (RK_TICK)remaining));
}

#if (RK_CONF_SYNCH_MESG == ON)
/* what timeout types that require synchronous channel cleanup? */
static RK_BOOL kTimeoutIsChannelWait_(UINT const timeoutType)
{
    return ((timeoutType == RK_TIMEOUT_SYNCH_SEND) ||
            (timeoutType == RK_TIMEOUT_SYNCH_RECV) ||
            (timeoutType == RK_TIMEOUT_SYNCH_CALL));
}
#endif

/*  claim an unlinked timeout while interrupts are still masked:
  detach the task from its object wait or change its wait state so a concurrent
  IRQ cannot complete the expired operation. Store the affected priority
  recipient for subsequent recalculation. */
static RK_ERR kTimeoutNodeClaim_(RK_TCB *const taskPtr,
                                 RK_TCB **const priorityRecipient)
{
    if (taskPtr->timeoutNode.timeoutType == RK_TIMEOUT_BLOCKING)
    {
        K_ASSERT(taskPtr->waitingQueuePtr != NULL);
        if (taskPtr->waitingQueuePtr == NULL)
        {
            return (RK_ERR_ERROR);
        }

        *priorityRecipient = kTaskPriorityRecipient(taskPtr);
        RK_ERR const err = kWaitQRemove(taskPtr->waitingQueuePtr, taskPtr);
#if (RK_CONF_MAILBOX == ON)
        if ((err == RK_ERR_SUCCESS) && (taskPtr->waitingMailboxPtr != NULL))
        {
            kTraceRecordObject(taskPtr->waitingMailboxPtr, RK_TRACE_OP_TIMEOUT,
                               RK_ERR_TIMEOUT, 0UL);
            taskPtr->waitingMailboxPtr = NULL;
        }
#endif
        return (err);
    }
    if (taskPtr->timeoutNode.timeoutType == RK_TIMEOUT_TIME_EVENT)
    {
        return (RK_ERR_SUCCESS);
    }
    if (taskPtr->timeoutNode.timeoutType == RK_TIMEOUT_EVENTFLAGS)
    {
        /* Leave the flag-wait state so a later IRQ can latch flags for the
         * next wait while the current wait completes with a timeout. */
        taskPtr->status = RK_BLOCKED;
        return (RK_ERR_SUCCESS);
    }
#if (RK_CONF_SYNCH_MESG == ON)
    if (kTimeoutIsChannelWait_(taskPtr->timeoutNode.timeoutType) == RK_TRUE)
    {
        *priorityRecipient = kChannelTimeout(taskPtr);
        return (RK_ERR_SUCCESS);
    }
#endif
    return (RK_ERR_ERROR);
}

/* Publish a completed wait on the ready queue at its current effective
  priority.
 A plain sleep ends normally.
 An expired object or event wait reports a timeout on resumption. */
static RK_BOOL kTimeoutEnqueueReady_(RK_TCB *const taskPtr,
                                     RK_BOOL const timedOut)
{
    RK_ERR const err = kTCBQEnq(&RK_gReadyQueue[taskPtr->priority], taskPtr);
    K_ASSERT(err == RK_ERR_SUCCESS);
    if (err == RK_ERR_SUCCESS)
    {
        taskPtr->timeOut = timedOut;
        taskPtr->status = RK_READY;
        kTimeoutNodeReset(&taskPtr->timeoutNode);
    }
    return (err == RK_ERR_SUCCESS);
}

/* end a claimed timeout in deferred context. recalc any affected
  priority inheritance chain before publishing the waiter as ready.
  Each resource owner or receiver derives its effective priority from its
  remaining priority constraints, so expiry of the highest-priority waiter
  allows the next highest donation to take effect. The priority operations
  protect their own calculations and queue updates with critical sections. */
static VOID kTimeoutNodeReady(RK_TCB *const taskPtr,
                              RK_TCB *const priorityRecipient)
{
    UINT const timeoutType = taskPtr->timeoutNode.timeoutType;
    if (priorityRecipient != NULL)
    {
        RK_TCB *const actor = (timeoutType == RK_TIMEOUT_BLOCKING) ? taskPtr : RK_gRunPtr;
        kTaskUpdateEffectivePrioChainFrom(priorityRecipient, actor);
    }
#if (RK_CONF_ASYNCH_MESG == ON)
    /*  expired message allocation can withdraw the ceiling acquired
     while waiting for a pool block. Recompute the waiter's own priority. */
    if ((timeoutType == RK_TIMEOUT_BLOCKING) && (taskPtr->status == RK_WAITING_ALLOC))
    {
        kTaskUpdateEffectivePrioChain(taskPtr);
    }
#endif
#if (RK_CONF_SYNCH_MESG == ON)
    if (kTimeoutIsChannelWait_(timeoutType) == RK_TRUE)
    {
        kTraceRecordObject(taskPtr->waitingChannelPtr, RK_TRACE_OP_TIMEOUT,
                           RK_ERR_TIMEOUT, 0UL);
    }
#endif

    RK_CR_AREA
    RK_CR_ENTER
    kTimeoutEnqueueReady_(taskPtr, timeoutType != RK_TIMEOUT_TIME_EVENT);
    RK_CR_EXIT
}

/* head is the earliest deadline. Its delta and the accumulated ticks
  are sufficient to test whether the task list has any due nodes. */
RK_BOOL kTimeoutsDue(VOID)
{
    return ((RK_gTimeOutListHeadPtr != NULL) &&
            (RK_gTimeOutListHeadPtr->dtick <= pendingTimeoutTicks));
}

/* Test a particular tsk's deadline while its timeout remains armed. Wait
  grants and priority calculations use this during deferred expiry. Walk
  backwards! to consume the deltas through the head, returning early if
  the available pending ticks cannot cover them. The caller protects the
  list with a critical section. */
RK_BOOL kTimeoutNodeExpired(RK_TIMEOUT_NODE const *node)
{
    if ((node->listRefPtr != &RK_gTimeOutListHeadPtr) ||
        (kTimeoutsDue() == RK_FALSE))
    {
        return (RK_FALSE);
    }

    RK_TICK remaining = pendingTimeoutTicks;
    while (node != NULL)
    {
        if (node->dtick > remaining)
        {
            return (RK_FALSE);
        }
        remaining -= node->dtick;
        node = node->prevPtr;
    }
    return (RK_TRUE);
}

/* advance the task timeout clock by one serviced SysTick in constant time.
 Decrement the head directly while it is in the future. With an expiry
  outstanding, accumulate further elapsed ticks for the next processing
  pass. Return whether at least one deadline is due. */
RK_BOOL kHandleTimeoutList(VOID)
{
    if (RK_gTimeOutListHeadPtr == NULL)
    {
        return (RK_FALSE);
    }
    if ((RK_gTimeOutListHeadPtr->dtick > 0UL) && (pendingTimeoutTicks == 0UL))
    {
        RK_gTimeOutListHeadPtr->dtick--;
    }
    else if (pendingTimeoutTicks < RK_MAX_PERIOD)
    {
        /* By RK_MAX_PERIOD elapsed ticks, every existing timeout is due. */
        pendingTimeoutTicks++;
    }
    return (kTimeoutsDue());
}

/* consume an expired head's delta from the pending ticks. Setting its
  delta to zero before removal keeps the successor's relative interval
  intact.  remaining elapsed ticks will be applied to later nodes. */
static RK_ERR kRemoveExpiredTimeoutHead_(RK_TIMEOUT_NODE *const node)
{
    pendingTimeoutTicks -= node->dtick;
    node->dtick = 0UL;
    RK_ERR const err = kRemoveTimeoutNode(node);
    K_ASSERT(err == RK_ERR_SUCCESS);
    return (err);
}

/* complete one plain sleep directly during SysTick. kSleepDelay(),
 kSleepUntil() and kSleepRelease() all use RK_TIMEOUT_TIME_EVENT. An
 isolated expiry requires only unlinking the timeout and updating the
 ready queue. The sleeper retains its current effective priority.
 a batch or an object wait uses deferred processing to bound ISR time.
 the caller has established that the head is due and masked interrupts. */
RK_BOOL kWakeSingleExpiredSleep(VOID)
{
    RK_TIMEOUT_NODE *const node = (RK_TIMEOUT_NODE *)RK_gTimeOutListHeadPtr;
    if (node->timeoutType != RK_TIMEOUT_TIME_EVENT)
    {
        return (RK_FALSE);
    }

    RK_TIMEOUT_NODE *const next = node->nextPtr;
    RK_TICK const remaining = pendingTimeoutTicks - node->dtick;
    /* If the successor is due too, defer the whole batch.
     * All subsequent deadlines follow in non-decreasing order. */
    if ((next != NULL) && (next->dtick <= remaining))
    {
        return (RK_FALSE);
    }

    if (kRemoveExpiredTimeoutHead_(node) != RK_ERR_SUCCESS)
    {
        return (RK_FALSE);
    }
    if (next != NULL)
    {
        /* Express the next future deadline relative to the current tick. */
        next->dtick -= remaining;
    }
    pendingTimeoutTicks = 0UL;

    RK_TCB *const taskPtr = K_GET_CONTAINER_ADDR(node, RK_TCB, timeoutNode);
    return (kTimeoutEnqueueReady_(taskPtr, RK_FALSE));
}

/*
!! critical:
  an IRQ cannot grant a wait during its expiry transition, while
  interrupts can run between priority updates. The scheduler can dispatch
 the completed task after deferred processing yields or finishes.

  Drain due task timeouts in PostProc, or in PendSV when PostProc is
  blocked inside a callback. Each iteration proceeds in three stages.

   mask IRQ -> unlink timeout and claim wait -> restore IRQ state
   recompute affected priorities (one critical section per task)
mask IRQ -> publish ready task -> restore IRQ state
*/
 VOID kProcessExpiredTimeouts(VOID)
{
    RK_CR_AREA
    while (1)
    {
        RK_CR_ENTER
        RK_TIMEOUT_NODE *const node = (RK_TIMEOUT_NODE *)RK_gTimeOutListHeadPtr;
        if (kTimeoutsDue() == RK_FALSE)
        {
            /* Apply any leftover ticks to the first future deadline. */
            if (node != NULL)
            {
                node->dtick -= pendingTimeoutTicks;
            }
            pendingTimeoutTicks = 0UL;
            RK_CR_EXIT
            return;
        }

        if (kRemoveExpiredTimeoutHead_(node) != RK_ERR_SUCCESS)
        {
            RK_CR_EXIT
            return;
        }
        RK_TCB *const taskPtr = K_GET_CONTAINER_ADDR(node, RK_TCB, timeoutNode);
        RK_TCB *priorityRecipient = NULL;
        RK_ERR const claimErr = kTimeoutNodeClaim_(taskPtr, &priorityRecipient);
        RK_CR_EXIT

        K_ASSERT(claimErr == RK_ERR_SUCCESS);
        if (claimErr == RK_ERR_SUCCESS)
        {
            kTimeoutNodeReady(taskPtr, priorityRecipient);
        }
    }
}
/* remove an armed node from either delta list. */
RK_ERR kRemoveTimeoutNode(RK_TIMEOUT_NODE *node)
{
    if (node == NULL)
        return (RK_ERR_NULL_TIMEOUT_NODE);

    if (kTimeoutNodeIsArmed(node) == RK_FALSE)
    {
        return (RK_ERR_ERROR);
    }

    if (node->nextPtr != NULL)
    {
        node->nextPtr->dtick += node->dtick;
        node->nextPtr->prevPtr = node->prevPtr;
    }

    if (node->prevPtr != NULL)
    {
        node->prevPtr->nextPtr = node->nextPtr;
    }
    else
    {
        *(node->listRefPtr) = node->nextPtr;
        if ((node->listRefPtr == &RK_gTimeOutListHeadPtr) &&
            (node->nextPtr == NULL))
        {
            pendingTimeoutTicks = 0UL;
        }
    }

    node->nextPtr = NULL;
    node->prevPtr = NULL;
    node->listRefPtr = NULL;
    node->dtick = 0UL;
    return (RK_ERR_SUCCESS);
}
