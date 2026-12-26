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

#ifndef RK_SYSTASKS_H
#define RK_SYSTASKS_H

#include <kenv.h>
#include <kcoredefs.h>
#include <kcommondefs.h>
#include <kobjs.h>

#ifdef __cplusplus
extern "C" {
#endif
extern RK_TASK_HANDLE RK_gIdleTaskHandle;
void IdleTask(void*);

#if (RK_CONF_POSTPROC == ON)
extern RK_TASK_HANDLE RK_gPostProcTaskHandle;

/* Post-processing deferral threshold:
 * if an ISR would wake/flush more than this many tasks, the work is deferred.
 * BroadcastMesg broadcasts defer only multi-receiver ISR wakeups.
 * Task callers perform fanout inline under scheduler protection.
 */
#ifndef RK_POSTPROC_DEFER_WAITERS_THRESHOLD
#define RK_POSTPROC_DEFER_WAITERS_THRESHOLD (3U)
#endif

#define RK_POSTPROC_JOB_SLEEPQ_WAKE     ((UINT)0x2)
#define RK_POSTPROC_JOB_TASK_TERMINATE  ((UINT)0x4)
#if (RK_CONF_BROADCAST_MESG == ON)
#define RK_POSTPROC_JOB_BROADCAST_MESG_WAKE ((UINT)0x5)
#endif

void PostProcSysTask(void*);
/* Call with interrupts disabled. */
RK_BOOL kPostProcCanDrainTimeouts(VOID);
VOID kPostProcSignalFromTick(RK_TASK_EVENT flags);
RK_ERR kPostProcJobEnq(UINT jobType, VOID *const objPtr, UINT nTasks);
#if defined(RK_QEMU_UNIT_TEST)
VOID kPostProcTestReset(VOID);
/* Optional regression probe at an interrupt-enabled broadcast step boundary. */
extern VOID kPostProcTestBroadcastStep(VOID *const) __attribute__((weak));
#endif
#else
static inline RK_BOOL kPostProcCanDrainTimeouts(VOID)
{
    return (RK_FALSE);
}
#endif
#ifdef __cplusplus
}
#endif
#endif /* KSYSTASKS_H */
