/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V0.93.2  | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* COMPONENT: SYSTEM TASKS                                                    */
/******************************************************************************/

#define RK_SOURCE_CODE
#include <ksystasks.h>
#include <ksch.h>
#include <kerr.h>
#include <ksleepq.h>
#include <kmesgq.h>
#include <kbroadcastmesg.h>
#include <ktrace.h>

UINT RK_gIdleStack[RK_CONF_IDLE_STACKSIZE] K_ALIGN(8);
UINT RK_gPostProcStack[RK_CONF_POSTPROC_STACKSIZE] K_ALIGN(8);

#define RK_POSTPROC_Q_LEN ((UINT)RK_NTHREADS)

/* deferred post-proc routines */
/* Broadcast fanout is deferred from ISRs, with short atomic list transitions. */
typedef struct RK_POSTPROC_JOB_ENTRY
{
    UINT jobType;
    VOID *objPtr;
    UINT nTasks;
} RK_POSTPROC_JOB_ENTRY;

static RK_POSTPROC_JOB_ENTRY RK_gPostProcQ[RK_POSTPROC_Q_LEN];
static volatile UINT RK_gPostProcHead = 0U;
static volatile UINT RK_gPostProcTail = 0U;
static volatile UINT RK_gPostProcCount = 0U;
static volatile RK_BOOL waitingForPostProcWork = RK_FALSE;
static volatile RK_TASK_EVENT pendingPostProcWork;

RK_BOOL kPostProcCanDrainTimeouts(VOID)
{
    RK_TASK_STATUS const status = RK_gPostProcTaskHandle->status;
    return (waitingForPostProcWork || (status == RK_READY) ||
            (status == RK_RUNNING));
}

/* Latch internal work flags and wake the blocked PostProc task. The caller
 * holds the critical section. Callbacks use separate event flags. */
static VOID kPostProcSignal_(RK_TASK_EVENT const flags, RK_BOOL const reschedule)
{
    pendingPostProcWork |= flags;
    if (waitingForPostProcWork)
    {
        waitingForPostProcWork = RK_FALSE;
        if (reschedule)
        {
            kReadySwtch(RK_gPostProcTaskHandle);
        }
        else
        {
            kReadyNoSwtch(RK_gPostProcTaskHandle);
        }
    }
}

VOID kPostProcSignalFromTick(RK_TASK_EVENT const flags)
{
    kPostProcSignal_(flags, RK_FALSE);
}

/* Remove the oldest deferred job while protecting the queue indices from
 * interrupts. */
static RK_ERR kPostProcJobDeq_(RK_POSTPROC_JOB_ENTRY *const jobPtr)
{
    RK_CR_AREA
    RK_CR_ENTER

    if ((jobPtr == NULL) || (RK_gPostProcCount == 0U))
    {
        RK_CR_EXIT
        return (RK_ERR_LIST_EMPTY);
    }

    *jobPtr = RK_gPostProcQ[RK_gPostProcHead];
    RK_gPostProcHead = (RK_gPostProcHead + 1U) % RK_POSTPROC_Q_LEN;
    RK_gPostProcCount -= 1U;

    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

/* Process up to one queue capacity of deferred jobs per pass. */
static VOID kRunPostProcJobs_(VOID)
{
    UINT budget = RK_POSTPROC_Q_LEN;

    while (budget > 0U)
    {
        RK_POSTPROC_JOB_ENTRY job;
        if (kPostProcJobDeq_(&job) != RK_ERR_SUCCESS)
        {
            break;
        }

        switch (job.jobType)
        {
#if (RK_CONF_SLEEP_QUEUE == ON)
            case RK_POSTPROC_JOB_SLEEPQ_WAKE:
                kSleepQueueWake((RK_SLEEP_QUEUE *)job.objPtr, job.nTasks, NULL);
                break;
#endif
#if ((RK_CONF_MESG_QUEUE == ON) && (RK_CONF_MESG_QUEUE_RESET == ON))
            case RK_POSTPROC_JOB_MESGQ_RESET:
                kMesgQueueReset((RK_MESG_QUEUE *)job.objPtr);
                break;
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
            case RK_POSTPROC_JOB_BROADCAST_MESG_WAKE:
                kBroadcastMesgWake((RK_BROADCAST_MESG *)job.objPtr,
                                    job.nTasks);
                break;
#endif
#if (RK_CONF_DYNAMIC_TASK == ON)
            case RK_POSTPROC_JOB_TASK_TERMINATE:
                kTaskTerminate((RK_TASK_HANDLE *)job.objPtr);
                break;
#endif
            default:
                break;
        }
        budget -= 1U;
    }
}

RK_ERR kPostProcJobEnq(UINT jobType, VOID *const objPtr, UINT nTasks)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((objPtr == NULL) || (RK_gPostProcTaskHandle == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        return (RK_ERR_OBJ_NULL);
    }

    UINT validType = RK_FALSE;
#if (RK_CONF_SLEEP_QUEUE == ON)
    if (jobType == RK_POSTPROC_JOB_SLEEPQ_WAKE)
    {
        validType = RK_TRUE;
    }
#endif
#if ((RK_CONF_MESG_QUEUE == ON) && (RK_CONF_MESG_QUEUE_RESET == ON))
    if (jobType == RK_POSTPROC_JOB_MESGQ_RESET)
    {
        validType = RK_TRUE;
    }
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
    if (jobType == RK_POSTPROC_JOB_BROADCAST_MESG_WAKE)
    {
        validType = RK_TRUE;
    }
#endif
    if (jobType == RK_POSTPROC_JOB_TASK_TERMINATE)
    {
        validType = RK_TRUE;
    }
    if (validType == RK_FALSE)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
        return (RK_ERR_INVALID_PARAM);
    }
#endif

    RK_CR_AREA
    RK_CR_ENTER

    if (RK_gPostProcCount >= RK_POSTPROC_Q_LEN)
    {
        RK_CR_EXIT
        return (RK_ERR_NOWAIT);
    }

    RK_gPostProcQ[RK_gPostProcTail].jobType = jobType;
    RK_gPostProcQ[RK_gPostProcTail].objPtr = objPtr;
    RK_gPostProcQ[RK_gPostProcTail].nTasks = nTasks;

    RK_gPostProcTail = (RK_gPostProcTail + 1U) % RK_POSTPROC_Q_LEN;
    RK_gPostProcCount += 1U;

    kPostProcSignal_(RK_POSTPROC_SIG, RK_TRUE);
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

#if defined(RK_QEMU_UNIT_TEST)
VOID kPostProcTestReset(VOID)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_gPostProcHead = 0U;
    RK_gPostProcTail = 0U;
    RK_gPostProcCount = 0U;

    pendingPostProcWork &= ~(RK_POSTPROC_SIG | RK_POSTPROC_TIMER_SIG);
    RK_CR_EXIT
}
#endif

/* Runs when no other task is ready. WFI lets the core sleep until an
 * interrupt can make work ready. */
VOID IdleTask(VOID *args)
{
    RK_UNUSEARGS

    while (1)
    {
        RK_ISB

        RK_WFI

        RK_DSB
    }
}

/* Enables SysTick, then blocks until the kernel signals deferred work.
 * Processes expired task waits and queued jobs, then runs due callouts and
 * rearms periodic timers. Task preemption is disabled while PostProc runs. */
VOID PostProcSysTask(VOID *args)
{
    RK_UNUSEARGS

    RK_REG_SYSTICK_CTRL |= 0x01;

    RK_CR_AREA
    while (1)
    {
        RK_CR_ENTER
        RK_TASK_EVENT const gotFlags = pendingPostProcWork;
        pendingPostProcWork = 0U;
        if (gotFlags == 0U)
        {
            waitingForPostProcWork = RK_TRUE;
            RK_gRunPtr->status = RK_BLOCKED;
            kPendCtxSwtch();
            RK_CR_EXIT
            continue;
        }
        RK_CR_EXIT

        if ((gotFlags & RK_POSTPROC_TIMEOUT_SIG) != 0U)
        {
            kProcessExpiredTimeouts();
        }

        if ((gotFlags & RK_POSTPROC_SIG) != 0U)
        {
            kRunPostProcJobs_();
        }

#if (RK_CONF_CALLOUT_TIMER == ON)
        if ((gotFlags & RK_POSTPROC_TIMER_SIG) != 0U)
        {
            while (RK_gTimerListHeadPtr != NULL &&
                   RK_gTimerListHeadPtr->dtick == 0)
            {
                RK_TIMEOUT_NODE *node = (RK_TIMEOUT_NODE *)RK_gTimerListHeadPtr;
                RK_gTimerListHeadPtr = node->nextPtr;
                kRemoveTimerNode(node);

                RK_TIMER *timer =
                    K_GET_CONTAINER_ADDR(node, RK_TIMER, timeoutNode);
                kTraceRecordObject(timer, RK_TRACE_OP_EXPIRE,
                                   RK_ERR_SUCCESS, timer->reload);
                if (timer->funPtr != NULL)
                {
                    timer->funPtr(timer->argsPtr);
                }
                if (timer->reload > 0)
                {
                    RK_TICK now = kTickGet();
                    RK_TICK base = timer->nextTime;
                    RK_TICK elapsed = K_TICK_DELTA(now, base);
                    RK_TICK skips = ((elapsed / timer->period) + 1);
                    RK_TICK offset = (RK_TICK)(skips * timer->period);
                    timer->nextTime = K_TICK_ADD(base, offset);
                    RK_TICK delay = K_TICK_DELTA(timer->nextTime, now);
                    if (delay == 0)
                        K_PANIC("0 DELAY TIMER");
                    kTimerReload(timer, delay);
                }
            }
        }
#endif
    }
}
