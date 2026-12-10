/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/** (C) 2026 Antonio Giacomelli <dev@kernel0.org>                             */
/**                                                                           */
/** VERSION: V0.93.0                                                          */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* RK0 PUBLIC API                                                             */
/******************************************************************************/

#ifndef RK_API_H
#define RK_API_H

#include <kexecutive.h>


/******************************************************************************/
/**
 * @brief              Initialise a new task. Task prototype:
 *
 *                     VOID taskFunc(VOID *args)
 *
 *                     (See RK_DECLARE_TASK convenience macro)
 *
 * @param taskHandlePtr Pointer to the Handle object for the task.
 *
 * @param taskFunc     Task's entry function.
 *
 * @param argsPtr      Pointer to initial task arguments.
 *
 * @param taskName     Task name. Standard size is 8 bytes.
 *                     (RK_OBJ_MAX_NAME_LEN)
 *
 * @param stackBufPtr     Pointer to the task stack (the array's name).
 *                        Must be aligned to an 8-byte boundary.
 *                        Must not be NULL.
 *
 * @param stackSize    Size of the task stack, in words. Must be at least
 *                     RK_MIN_STACKSIZE and even, so the initial stack frame
 *                     remains 8-byte aligned.
 *
 *
 * @param priority     Task priority - valid range: 0-31.(0 is highest).
 *                     Priority 0 is legal for application tasks, but it is
 *                     also used by PostProcSysTask. Equal-priority readiness
 *                     does not preempt the running task, so long-running
 *                     priority-0 application code can delay callouts and
 *                     deferred wake processing.
 *
 * @param preempt   Scheduling mode for this task:
 *                  RK_PREEMPT or RK_NO_PREEMPT only.
 *
 *                  If RK_NO_PREEMPT is selected, once dispatched the task
 *                  will not be preempted by user tasks until it blocks,
 *                  yields, or otherwise leaves RUNNING.
 *                  Non-preemptible tasks are typically used for short,
 *                  bounded service routines.
 *
 * @return
 *                  RK_ERR_SUCCESS            Task created.
 *                  RK_ERR_OBJ_NULL           Any required pointer is NULL.
 *                  RK_ERR_INVALID_ISR_PRIMITIVE
 *                                              Called from ISR context.
 *                  RK_ERR_INVALID_PARAM      Invalid stack size or preempt mode.
 *                  RK_ERR_INVALID_PRIO       Priority is out of range.
 *                  RK_ERR_TASK_POOL_EMPTY    No free TCB slot in the task pool.
 *                  RK_ERR_ERROR              Internal failure creating the task.
 *
 *
 */

RK_ERR kTaskInit(RK_TASK_HANDLE *taskHandlePtr, const RK_TASKENTRY taskFunc,
                   VOID *argsPtr, CHAR *const taskName,
                   RK_STACK *const stackBufPtr, const ULONG stackSize,
                   const RK_PRIO priority, const RK_OPTION preempt);
#define kCreateTask kTaskInit /* alias*/
#if (RK_CONF_DYNAMIC_TASK == ON)
/**
 * @brief Spawn a runtime task using the shared task pool and a user-selected
 *        stack partition.
 *        The spawned task stack size is the partition block size (in words).
 *        Controlled by RK_CONF_DYNAMIC_TASK in kconfig.h.
 * @param taskAttrPtr Pointer to dynamic task attributes.
 * @param taskHandlePtr Receives task handle.
 * @return
 *                  RK_ERR_SUCCESS            Task spawned.
 *                  RK_ERR_OBJ_NULL           Required attribute pointer is NULL.
 *                  RK_ERR_INVALID_ISR_PRIMITIVE
 *                                              Called from ISR context.
 *                  RK_ERR_INVALID_PARAM      Invalid preempt mode or invalid
 *                                              partition block geometry.
 *                  RK_ERR_INVALID_PRIO       Priority is out of range.
 *                  RK_ERR_INVALID_OBJ        `stackMemPtr` is not a valid
 *                                              initialised memory partition.
 *                  RK_ERR_TASK_POOL_EMPTY    No free stack block in partition
 *                                              or no free TCB in task pool.
 *                  RK_ERR_ERROR              Internal failure creating the task.
 */
RK_ERR kTaskSpawn(RK_DYNAMIC_TASK_ATTR const *taskAttrPtr,
                  RK_TASK_HANDLE *taskHandlePtr);
#endif

#if (RK_CONF_DYNAMIC_TASK == ON)
/**
 * @brief Terminate a dynamic task and return its resources to the pools.
 *        If the running task terminates itself, the operation is deferred to
 *        PostProc and the caller is pended for a context switch.
 * @param taskHandlePtr Address of a task handle variable.
 *                      On success, *taskHandlePtr is set to NULL.
 * @return
 *                  RK_ERR_SUCCESS            Task terminated.
 *                  RK_ERR_OBJ_NULL           Handle pointer is NULL.
 *                  RK_ERR_TASK_POOL_NOT_INIT Task pool not initialised.
 *                  RK_ERR_INVALID_ISR_PRIMITIVE
 *                                              Called from ISR context.
 *                  RK_ERR_OBJ_NOT_INIT       Target task is not initialised.
 *                  RK_ERR_INVALID_OBJ        System task, static task, or
 *                                              invalid object.
 *                  RK_ERR_TASK_INVALID_ST    Target task cannot be terminated
 *                                              in its current state.
 *                  RK_ERR_NOWAIT             Deferred terminate queue full.
 */
RK_ERR kTaskTerminate(RK_TASK_HANDLE *taskHandlePtr);


/**
 * @brief Terminate the caller dynamic task using deferred self-termination
 *        semantics.
 * @return
 *                  RK_ERR_SUCCESS            Caller accepted termination.
 *                  RK_ERR_INVALID_ISR_PRIMITIVE
 *                                              Called from ISR context.
 *                  RK_ERR_INVALID_OBJ        Caller is invalid, system task,
 *                                              or static task.
 *                  Plus all outputs from kTaskTerminate() for the caller task.
 */
RK_ERR kTaskTerminateSelf(VOID);
#endif

/**
 * @brief Suspend the running task until another task or ISR resumes it.
 *
 *        The caller is not placed on a wait queue and no timeout is attached;
 *        its TCB status becomes RK_SELF_SUSPENDED and a context switch is
 *        requested immediately.
 *
 * @return
 *                  RK_ERR_SUCCESS            Caller suspended and later resumed.
 *                  RK_ERR_INVALID_ISR_PRIMITIVE
 *                                              Called from ISR context.
 *                  RK_ERR_TASK_INVALID_ST    Called while scheduler is locked,
 *                                              IRQs are disabled, or no task is
 *                                              currently running.
 */
RK_ERR kTaskSelfSuspend(VOID);
#ifndef kSuspend
#define kSuspend() do { kTaskSelfSuspend(); } while (0)
#endif
/**
 * @brief Resume a task that suspended itself with kTaskSelfSuspend().
 *
 *        May be called from task or ISR context. The target task is moved to
 *        READY with the normal scheduler wake path.
 *        A request to an initialised task that is not RK_SELF_SUSPENDED
 *        increments its lostSignals counter without changing its state.
 *        This is a positive, non-faulty return, including when targeting the
 *        running task; no error handler is invoked for a lost resume signal.
 *        The counter starts at zero when the task is initialised. State checks
 *        and counting remain active when error checking is disabled.
 *
 * @param taskHandle Target task handle.
 * @return
 *                  RK_ERR_SUCCESS            Target task was readied.
 *                  RK_ERR_TASK_NOT_SUSPENDED  Positive: no suspended recipient.
 *                  RK_ERR_OBJ_NULL           Target handle is NULL.
 *                  RK_ERR_INVALID_OBJ        Target is not an initialised task.
 */
RK_ERR kTaskResume(RK_TASK_HANDLE const taskHandle);
#ifndef kResume
#define kResume(t) do { kTaskResume(t); } while(0)
#endif

#if (RK_CONF_DYNAMIC_OBJECTS == ON)
/**
 * @brief Initialise kernel-owned dynamic object partitions.
 *        Applications normally use RK_INIT_OBJ_PARTITIONS before
 *        kSemaphoreCreate(), kMutexCreate(), kSleepQueueCreate(),
 *        kMesgQueueCreate(), kBroadcastMesgCreate(), kTimerCreate(), or kMRMCreate().
 * @return RK_ERR_SUCCESS on success, or a propagated partition init error.
 */
RK_ERR kObjPartitionsInit(VOID);
#ifndef RK_INIT_OBJ_PARTITIONS
#define RK_INIT_OBJ_PARTITIONS do { kObjPartitionsInit(); } while(0);
#endif
#else
#ifndef RK_INIT_OBJ_PARTITIONS
#define RK_INIT_OBJ_PARTITIONS do { } while(0);
#endif
#endif

/**
 * @brief Declare data needed to create a task
 * @param HANDLE Task Handle
 * @param TASKENTRY Task's entry function
 * @param STACKBUF  Array's name for the task's stack
 * @param NWORDS    Stack Size in number of WORDS (even)
 */
#ifndef RK_DECLARE_TASK
#define RK_DECLARE_TASK(HANDLE, TASKENTRY, STACKBUF, NWORDS)                   \
    VOID TASKENTRY(VOID *args);                                                \
    RK_STACK STACKBUF[NWORDS] K_ALIGN(8);                                      \
    RK_TASK_HANDLE HANDLE;
#endif

/**
 * @brief Declare a dynamic task handle (no static stack buffer).
 */
#ifndef RK_DECLARE_DYNAMIC_TASK
#define RK_DECLARE_DYNAMIC_TASK(HANDLE, TASKENTRY)                              \
    VOID TASKENTRY(VOID *args);                                                \
    RK_TASK_HANDLE HANDLE;
#endif

/**
 * @brief Declare a dynamic task stack partition storage.
 */
#ifndef RK_DECLARE_DYNAMIC_STACK_POOL
#define RK_DECLARE_DYNAMIC_STACK_POOL(PARTITION, STACKBUF, NBLOCKS, NWORDS)     \
    RK_MEM_PARTITION PARTITION;                                                 \
    RK_STACK STACKBUF[NBLOCKS][NWORDS] K_ALIGN(8);
#endif

/**
 * @brief Initialises the kernel. To be called in main()
 *        after hardware initialisation.
 */
VOID kInit(VOID);
#ifndef kKernelInit
#define kKernelInit() do { kInit(); } while(0)
#endif

/**
 * @brief Yields the current task.
 *        Note, the highest priority task should be RUNNING.
 *        Yielding is meaningful for FIFO discipline among
 *        tasks of with the same priority.
 */
VOID kYield(VOID);
#ifndef kRelinquish
#define kRelinquish() do { kYield(); } while(0)
#endif

/**
 * @brief  Returns the handle of the currently running task.
 * @return Task handle of the caller.
 */
RK_TASK_HANDLE kTaskGetRunningHandle(VOID);

/**
 * @brief  Returns the name of the currently running task (pointer).
 * @return Const pointer to task name string.
 */
const CHAR *kTaskGetRunningName(VOID);

/**
 * @brief  Retrieves a task's TID.
 * @param  taskHandle Target task handle.
 * @return TID of the task.
 */
RK_TID kTaskGetID(RK_TASK_HANDLE taskHandle);


/**
 * @brief  Copies a task's name into the provided buffer.
 * @param  taskHandle Target task handle.
 * @param  buf        Destination buffer (size >= RK_OBJ_MAX_NAME_LEN).
 * @return RK_ERR_SUCCESS on copy, RK_ERR_OBJ_NULL if params are NULL.
 */
RK_ERR kTaskGetName(RK_TASK_HANDLE taskHandle, CHAR *buf);

/**
 * @brief  Returns a task's current priority.
 * @param  taskHandle Target task handle.
 * @return Priority of the task.
 */
RK_PRIO kTaskGetPrio(RK_TASK_HANDLE taskHandle);

/******************************************************************************/
/*PREEMPT DISABLE/ENABLE*/
/******************************************************************************/
/**
 * @brief Locks the scheduler so the current task cannot be preempted by another
 *        user task. Locks are nested.
 */
extern VOID kSchLock(VOID);
#ifndef kPreemptDisable
#define kPreemptDisable kSchLock
#endif
/**
 * @brief Unlocks the scheduler. If the number of nested locks is 0, any delayed
 *        task switching happens immediately after unlocking.
 */
extern VOID kSchUnlock(VOID);
#ifndef kPreemptEnable
#define kPreemptEnable kSchUnlock
#endif

/******************************************************************************/
/* TASK'S EVENT TOKEN REGISTER (EVFLAGS)                                      */
/******************************************************************************/
/**
 * @brief               A task check for events set on its
 *                        event register.
 * @param required      Events required a bitstring (flags)
 *
 * @param options       RK_EVENT_ANY - any of the required event flags
 *                      satisfies the waiting condition if set.
 *                      RK_EVENT_ALL - all required flags need to be set
 *                      to satisfy the waiting condition.
 *
 * @param gotFlagsPtr    Pointer to RK_TASK_EVENT to store the state of the
 *                       flags when condition is met, before they are cleared.
 *                      (opt. NULL)
 *
 * @param timeout       Waiting time until condition is met.
 *
 * @return              Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsucessful:
 *                                   RK_ERR_FLAGS_NOT_MET
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_INVALID_TIMEOUT
 *                      Errors:
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kEventGet(RK_TASK_EVENT const required, RK_OPTION const options,
                 RK_TASK_EVENT *const gotFlagsPtr, RK_TICK timeout);
/**
 * @brief             Post a combination of event flags to a task.
 *                    This combination is OR'ed to the current flags.
 *
 * @param taskHandle    Receiver Task handle
 *
 * @param mask         Bitmask to be OR'ed (0UL is invalid)
 *
 * @return
 *                     Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                  RK_ERR_OBJ_NULL
 *                                  RK_ERR_INVALID_PARAM
 */
RK_ERR kEventSet(RK_TASK_HANDLE const taskHandle, RK_TASK_EVENT const mask);

/**
 * @brief                   Retrieves current event register state of a task
 *
 * @param taskHandle    Handle of the Target task.
 *                    If NULL the target is the caller. (error if on an ISR)
 *
 * @param gotFlagsPtr   Pointer to store the current events
 * @return              Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kEventQuery(RK_TASK_HANDLE const taskHandle,
                   RK_TASK_EVENT *const gotFlagsPtr);
/**
 * @brief Clears specified flags
 * @param taskHandle   Target task. NULL sets the target as the caller task.
 * @param flagsToClear Positions to clear. 0UL is invalid.
 * @return              Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   (if taskHandle == NULL)
 *                                   RK_ERR_INVALID_PARAM
 *
 */
RK_ERR kEventClear(RK_TASK_HANDLE const taskHandle,
                   RK_TASK_EVENT const flagsToClear);

#if (RK_CONF_EXCHG == ON)
/**
 * @brief Initialise an empty, zero-initialised Exchange with one copied slot.
 * mesgWords is 1, 2, 4, or 8. Supply that many words of application-owned,
 * word-aligned storage in bufPtr and keep it available to the Exchange.
 * Trace builds register the control block. Unregister a temporary Exchange
 * with kTraceUnregisterObject() before its control block leaves scope.
 */
RK_ERR kExchangeInit(RK_EXCHANGE *const kobj, VOID *const bufPtr,
                     ULONG const mesgWords);

/**
 * @brief Set callbacks for successful kExchangePost() and kExchangePend().
 * Pass NULL for either callback to disable it. Each runs after the slot
 * changes, inside the Exchange critical section, in the caller's context.
 * Callbacks must be short and non-blocking. They may signal other objects.
 * messagePtr is the caller's source or receive buffer, valid during the call.
 * Only post and pend invoke these callbacks.
 */
RK_ERR kExchangeInstallCallbacks(RK_EXCHANGE *const kobj,
                                 RK_EXCHANGE_CALLBACK const postCbk,
                                 RK_EXCHANGE_CALLBACK const pendCbk,
                                 VOID *const context);

/**
 * @brief Copy a message into an empty Exchange.
 * A task can wait for space with finite ticks or RK_WAIT_FOREVER. RK_NO_WAIT
 * returns RK_ERR_BUFFER_FULL if occupied and is the only ISR option.
 * Keep the full-sized source valid and unchanged until return. Filling the
 * slot wakes the highest-priority waiting receiver, FIFO among equals.
 */
RK_ERR kExchangePost(RK_EXCHANGE *const kobj, VOID const *const sendPtr,
                     RK_TICK const timeout);

/**
 * @brief Copy a message into the slot, replacing any pending value.
 * Task and ISR callers can overwrite. The source has the full slot size.
 */
RK_ERR kExchangeOverwrite(RK_EXCHANGE *const kobj, VOID const *const sendPtr);

/**
 * @brief Copy the message to recvPtr, empty the slot, and wake a waiting sender.
 * Task callers can use RK_NO_WAIT, a finite timeout, or RK_WAIT_FOREVER.
 * ISR callers use RK_NO_WAIT. recvPtr must hold the configured slot size.
 * A woken receiver copies into its buffer when it resumes, using the original
 * deadline if it must wait again. A failed receive leaves the output unchanged.
 */
RK_ERR kExchangePend(RK_EXCHANGE *const kobj, VOID *const recvPtr,
                     RK_TICK const timeout);

/**
 * @brief Copy the pending message to recvPtr without consuming it or waiting.
 * recvPtr must hold the configured slot size. Returns RK_ERR_BUFFER_EMPTY
 * if the slot is empty. May be called from task or ISR context.
 */
RK_ERR kExchangePeek(RK_EXCHANGE *const kobj, VOID *const recvPtr);
#endif /* RK_CONF_EXCHG */

/******************************************************************************/
/* SEMAPHORES (COUNTING/BINARY)                                               */
/******************************************************************************/
#if (RK_CONF_SEMAPHORE == ON)
/**
 * @brief               Initialise a semaphore with a fixed waiter order.
 * @param kobj          Semaphore address
 * @param initValue     Initial value (0 <= initValue <= maxValue)
 * @param maxValue      Maximum value - after reaching this value the
 * semaphore does not increment its counter.
 * @param waitOrder     RK_WAIT_PRIORITY selects the highest effective priority
 *                      first (FIFO among equal priorities). RK_WAIT_FIFO uses
 *                      arrival order and preserves positions on priority changes.
 *                      This affects permit handoff, not ready-task scheduling.
 * @note                Invalid order returns RK_ERR_INVALID_PARAM even when
 *                      error checking is disabled.
 * @return              Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 *                                   RK_ERR_ERROR
 */

RK_ERR kSemaphoreInit(RK_SEMAPHORE *const kobj, UINT const initValue,
                      UINT const maxValue, RK_OPTION const waitOrder);
#define kSemaCountInit(p, v, o) \
    kSemaphoreInit(p, v, 0xFFFFFFFFU, o)

/* typically: v=1 for mutex behaviour, v=0 for a synchronisation */
#define kSemaBinInit(p, v, o) kSemaphoreInit(p, v, 1U, o)
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
/** Allocate and initialise a semaphore with the selected waiter order. */
RK_ERR kSemaphoreCreate(RK_SEMAPHORE_HANDLE *const semaHandlePtr,
                        UINT const initValue, UINT const maxValue,
                        RK_OPTION const waitOrder);
RK_ERR kSemaphoreDestroy(RK_SEMAPHORE_HANDLE *const semaHandlePtr);
#endif

/**
 * @brief           Wait on a semaphore
 * @param kobj      Semaphore address
 * @param timeout   Maximum suspension time
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_SEMA_BLOCKED
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_INVALID_TIMEOUT
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kSemaphorePend(RK_SEMAPHORE *const kobj, const RK_TICK timeout);

#define kSemaP(s, t) do { kSemaphorePend((s), (t)); } while(0)

/**
 * @brief           Signal a semaphore
 * @param kobj      Semaphore address
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_SEMA_FULL
 *
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 */
RK_ERR kSemaphorePost(RK_SEMAPHORE *const kobj);
#define kSemaV(s) do { kSemaphorePost((s)); } while(0)


/**
 * @brief           Retrieve the counter's value of a semaphore
 * @param  kobj     Semaphore address
 * @param  countPtr Pointer to INT to store the semaphore's counter value.
 *                  A negative value means the number of
 * blocked tasks. A non-negative value is the semaphore's count.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *
 */
RK_ERR kSemaphoreQuery(RK_SEMAPHORE const *const kobj, INT *const countPtr);

#endif
/******************************************************************************/
/* MUTEX LOCK                                                                 */
/******************************************************************************/
#if (RK_CONF_MUTEX == ON)
/**
 * @brief             Initialise a mutex.
 * @param kobj        Mutex address.
 * @param protocol    RK_NO_PROTOCOL, RK_PRIO_INHERITANCE, or RK_PRIO_CEILING.
 * @param ceilingPrio Highest nominal priority of any task that may lock an
 *                    RK_PRIO_CEILING mutex. Lower numeric values are higher
 *                    priorities. Pass RK_NO_CEILING for RK_NO_PROTOCOL or
 *                    RK_PRIO_INHERITANCE; the value is ignored for those
 *                    protocols.
 * @note              With RK_PRIO_CEILING, deadlock prevention requires
 *                    correct static ceilings, IPCP on every mutex in a
 *                    possible lock cycle, and bounded critical sections that
 *                    do not voluntarily suspend.
 * @return            Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_ERROR
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kMutexInit(RK_MUTEX *const kobj, RK_OPTION const protocol,
                  RK_PRIO const ceilingPrio);

#if (RK_CONF_DYNAMIC_OBJECTS == ON)
RK_ERR kMutexCreate(RK_MUTEX_HANDLE *const mutexHandlePtr, UINT protocol,
                    RK_PRIO const ceilingPrio);
RK_ERR kMutexDestroy(RK_MUTEX_HANDLE *const mutexHandlePtr);
#endif

/**
 * @brief           Lock a mutex
 * @param kobj      mutex address
 * @param timeout   Maximum suspension time
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_MUTEX_LOCKED
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_INVALID_TIMEOUT
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_MUTEX_REC_LOCK
 *                                   RK_ERR_INVALID_PRIO
 */
RK_ERR kMutexLock(RK_MUTEX *const kobj, RK_TICK const timeout);

/**
 * @brief           Unlock a mutex
 * @param kobj      mutex address
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   RK_ERR_MUTEX_NOT_LOCKED
 *                                   RK_ERR_MUTEX_NOT_OWNER
 */
RK_ERR kMutexUnlock(RK_MUTEX *const kobj);
/**
 * @brief Retrieves the state of a mutex (locked/unlocked)
 * @param statePtr Pointer to store the retrieved state
 *                 (0 unlocked, 1 locked)
 * @return Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_BUFFER_FULL
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 */
RK_ERR kMutexQuery(RK_MUTEX const *const kobj, UINT *const statePtr);

#endif

/******************************************************************************/
/* BARRIER                                                                    */
/******************************************************************************/
#if (RK_CONF_BARRIER == ON)
/**
 * @brief           Initialise a cyclic barrier.
 * @param kobj      Pointer to RK_BARRIER object.
 * @param parties   Number of tasks required to release a barrier round.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kBarrierInit(RK_BARRIER *const kobj, UINT const parties);

/**
 * @brief           Initialise a cyclic barrier with a phase priority ceiling.
 *                  Tasks that join this barrier run no lower than ceilingPrio
 *                  until they leave it. kBarrierWait() also joins the current
 *                  task lazily, protecting later cyclic phases.
 * @param kobj      Pointer to RK_BARRIER object.
 * @param parties   Number of tasks required to release a barrier round.
 * @param ceilingPrio Highest priority required by any participating task, or
 *                    RK_BARRIER_PRIO_CEILING_NONE.
 *                    Lower numeric RK_PRIO values represent higher scheduler
 *                    priorities.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 *                                   RK_ERR_INVALID_PRIO
 */
RK_ERR kBarrierInitCeiling(RK_BARRIER *const kobj,
                           UINT const parties,
                           RK_PRIO const ceilingPrio);

/**
 * @brief           Join a ceiling-enabled barrier before doing phase work.
 *                  This applies the barrier ceiling immediately. Joining a
 *                  barrier without a ceiling is a no-op.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   RK_ERR_INVALID_PRIO
 *                                   RK_ERR_TASK_INVALID_ST
 */
RK_ERR kBarrierJoin(RK_BARRIER *const kobj);

/**
 * @brief           Leave a ceiling-enabled barrier after the task is no longer
 *                  a participant. This removes the barrier ceiling from the
 *                  current task.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   RK_ERR_TASK_INVALID_ST
 */
RK_ERR kBarrierLeave(RK_BARRIER *const kobj);

/**
 * @brief           Wait for all parties in the current barrier round.
 *                  The last arriving task releases every waiter and starts
 *                  the next round.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   RK_ERR_INVALID_PRIO
 *                                   RK_ERR_TASK_INVALID_ST
 */
RK_ERR kBarrierWait(RK_BARRIER *const kobj);
#endif

/******************************************************************************/
/* SLEEP QUEUE                                                                */
/******************************************************************************/
#if (RK_CONF_SLEEP_QUEUE == ON)
/**
 * @brief           Initialise a Sleep Queue with a fixed waiter order.
 * @param kobj      Pointer to RK_SLEEP_QUEUE object
 * @param waitOrder RK_WAIT_PRIORITY selects the highest effective priority
 *                  first (FIFO among equal priorities). RK_WAIT_FIFO uses
 *                  arrival order and preserves positions on priority changes.
 *                  Signals and limited wakes follow this order. Broadcasts
 *                  ready every waiter; execution remains priority scheduled.
 *                  Initialisation clears the lostSignals diagnostic counter.
 * @note            Invalid order returns RK_ERR_INVALID_PARAM even when
 *                  error checking is disabled.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kSleepQueueInit(RK_SLEEP_QUEUE *const kobj,
                       RK_OPTION const waitOrder);
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
/** Allocate and initialise a Sleep Queue with the selected waiter order. */
RK_ERR kSleepQueueCreate(RK_SLEEP_QUEUE_HANDLE *const sleepqHandlePtr,
                         RK_OPTION const waitOrder);
RK_ERR kSleepQueueDestroy(RK_SLEEP_QUEUE_HANDLE *const sleepqHandlePtr);
#endif
/**
 * @brief           Puts the running task to sleep on a Sleep Queue.
 * @param kobj      Pointer to a RK_SLEEP_QUEUE object
 * @param timeout   Suspension time.
 * @return              Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_NOWAIT
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_INVALID_TIMEOUT
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kSleepQueueSleep(RK_SLEEP_QUEUE *const kobj, const RK_TICK timeout);

/**
 * @brief       Wakes tasks sleeping on a Sleep Queue.
 *              An empty queue increments lostSignals once per call, including
 *              broadcasts (nTasks == 0), without retaining a signal token.
 * @param kobj  Pointer to a RK_SLEEP_QUEUE object
 * @param nTasks    Number of tasks to wake in the configured order (0 if all)
 * @param uTasksPtr Pointer to store the number
 *                  of unreleased tasks, if any (opt. NULL).
 *                  If called from ISR, execution may be deferred to the
 *                  post-processing system task and uTasksPtr must be NULL.
 * @return      Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_EMPTY_WAITING_QUEUE
 *                                   RK_ERR_NOWAIT

 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_PARAM
 */

RK_ERR kSleepQueueWake(RK_SLEEP_QUEUE *const kobj, UINT nTasks,
                       UINT *uTasksPtr);
#ifndef kSleepQueueFlush
#define kSleepQueueFlush(o) kSleepQueueWake(o, 0, NULL)
#endif

/**
 * @brief       Wakes the first task in the configured waiter order.
 *              An empty queue increments lostSignals once per call.
 * @param kobj  Pointer to a RK_SLEEP_QUEUE object
 * @return      Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_EMPTY_WAITING_QUEUE
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 */
RK_ERR kSleepQueueSignal(RK_SLEEP_QUEUE *const kobj);

/**
 * @brief               Wakes a specific task. Task is removed from the
 *                      Sleep Queue and switched to READY.
 *                      An empty queue increments lostSignals once per call.
 * @param kobj          Pointer to a Sleep Queue.
 * @param taskHandle    Handle of the task to be woken.
 * @return      Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_EMPTY_WAITING_QUEUE
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 */
RK_ERR kSleepQueueReady(RK_SLEEP_QUEUE *const kobj, RK_TASK_HANDLE taskHandle);

/**
 * @brief               Moves a READY task to a Sleep Queue.
 *                      Tasks in other states, including the running task,
 *                      cannot be blocked with this API.
 * @param kobj          Pointer to a Sleep Queue.
 * @param handle        Handle of the task.
 * @return RK_ERR       Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kSleepQueueUnready(RK_SLEEP_QUEUE *const kobj,
                          RK_TASK_HANDLE handle);

/**
 * @brief  Retrieves the number of tasks waiting on the queue.
 * @param  kobj      Pointer to a RK_SLEEP_QUEUE object
 * @param  nTasksPtr Pointer to where store the value
 * @return Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_BUFFER_FULL
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 */
RK_ERR kSleepQueueQuery(RK_SLEEP_QUEUE const *const kobj,
                        ULONG *const nTasksPtr);

#endif


#if (RK_CONF_MESG_QUEUE == ON)
/******************************************************************************/
/* MESSAGE QUEUE                                                              */
/******************************************************************************/
/**
 * @brief                         Initialise a Message Queue
 * @param kobj                Queue address
 * @param bufPtr                Allocated memory. See convenience macro
 *                        K_MESGQ_DECLARE_BUF to declare a buffer
 *                        given providing a the item data type and the
 *                        desired number of items.
 *
 * @param mesgWords         Message size in words (1, 2, 4 or 8)
 *                        See convenience macro RK_MESGQ_MESG_SIZE_WORDS
 *
 *
 * @param nMesg                 Max number of messages
 * @return                        Successful:
 *                                   RK_ERR_SUCCESS
 *                        Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_MSG_SIZE
 *                                   RK_ERR_INVALID_DEPTH
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 */
RK_ERR kMesgQueueInit(RK_MESG_QUEUE *const kobj, VOID *const bufPtr,
                      const ULONG mesgWords, const ULONG nMesg);
#define kMboxInit(kobj, bufPtr, MESG_WORDS)                                    \
    kMesgQueueInit((kobj), (bufPtr), (MESG_WORDS), 1UL)

#if (RK_CONF_DYNAMIC_OBJECTS == ON)
RK_ERR kMesgQueueCreate(RK_MESG_QUEUE_HANDLE *const queueHandlePtr,
                        VOID *const bufPtr,
                        ULONG const mesgWords, ULONG const nMesg);
RK_ERR kMesgQueueDestroy(RK_MESG_QUEUE_HANDLE *const queueHandlePtr);
#define kMboxCreate kMesgQueueCreate
#define kMboxDestroy kMesgQueueDestroy
#endif
#if (RK_CONF_MESG_QUEUE_SEND_CALLBACK == ON)

/**
 * @brief            Install callback invoked after a successful send.
 * @param kobj       Queue address
 * @param cbk        Callback pointer executed within a successful send
 *                   - must be short, non-blocking.
 *                   (NULL to remove)
 * @return           Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 */
RK_ERR kMesgQueueInstallSendCbk(RK_MESG_QUEUE *const kobj,
                                VOID (*cbk)(RK_MESG_QUEUE *));

#endif

#if (RK_CONF_MESG_QUEUE_RECV_CALLBACK == ON)
/**
 * @brief Set a short, non-blocking callback for successful receives.
 * Runs in the receiver's context inside kMesgQueueRecv()'s critical section,
 * after the message has been copied. Pass NULL to remove it.
 */
RK_ERR kMesgQueueInstallRecvCbk(RK_MESG_QUEUE *const kobj,
                                VOID (*cbk)(RK_MESG_QUEUE *));
#endif

/**
 * @brief           Receive a message from a queue
 * @param kobj      Queue address
 * @param recvPtr   Receiving address
 * @param timeout   Suspension time
 *  @return         Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_BUFFER_EMPTY
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_INVALID_TIMEOUT
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kMesgQueueRecv(RK_MESG_QUEUE *const kobj, VOID *const recvPtr,
                      const RK_TICK timeout);

/**
 * @brief           Send a message to a message queue
 * @param kobj      Queue address
 * @param sendPtr   Message address
 * @param timeout   Suspension time
 *  @return         Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_BUFFER_FULL
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_INVALID_TIMEOUT
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kMesgQueueSend(RK_MESG_QUEUE *const kobj, VOID *const sendPtr,
                      const RK_TICK timeout);


#if (RK_CONF_MESG_QUEUE_RESET == ON)
/**
 * @brief           Resets a Message Queue to its initial state.
 *                  Any blocked tasks are released.
 *                  If called from ISR, execution may be deferred to the
 *                  post-processing system task.
 * @param kobj      Message Queue address.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_NOT_INIT
 */

RK_ERR kMesgQueueReset(RK_MESG_QUEUE *const kobj);
#endif

#if (RK_CONF_MESG_QUEUE_PEEK == ON)
/**
 * @brief           Receive the front message of a queue
 *                  without changing its state
 * @param kobj      Queue object address
 * @param recvPtr   Receiving pointer
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_BUFFER_EMPTY
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 */
RK_ERR kMesgQueuePeek(RK_MESG_QUEUE const *const kobj, VOID *const recvPtr);
#endif

#if (RK_CONF_MESG_QUEUE_JAM == ON)
/**
 * @brief           Sends a message to the queue front.
 * @param kobj      (Message Queue) Queue address
 * @param sendPtr   Message address
 * @param timeout   Suspension time
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_BUFFER_FULL
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_INVALID_TIMEOUT
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kMesgQueueJam(RK_MESG_QUEUE *const kobj, VOID *const sendPtr,
                     const RK_TICK timeout);
#endif

#if (RK_CONF_MESG_QUEUE_QUERY == ON)
/**
 * @brief           Retrieves message queue counters.
 * @param kobj      (Message Queue) Queue address
 * @param nMesgPtr  Pointer to store the retrieved number (opt NULL).
 * @param nWaitRPtr Pointer to store the number of waiting receivers (opt NULL).
 * @param nWaitSPtr Pointer to store the number of waiting senders (opt NULL).
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_INVALID_PARAM
 */

RK_ERR kMesgQueueQuery(RK_MESG_QUEUE const *const kobj, UINT *const nMesgPtr,
                       UINT *const nWaitRPtr, UINT *const nWaitSPtr);
#ifndef kMesgQueueQueryMessageCount
#define kMesgQueueQueryMessageCount(KOBJ, N_MESG_PTR)                          \
    kMesgQueueQuery((KOBJ), (N_MESG_PTR), (NULL), (NULL))
#endif
#ifndef kMesgQueueQueryWaitingReceivers
#define kMesgQueueQueryWaitingReceivers(KOBJ, N_WAIT_R_PTR)                    \
    kMesgQueueQuery((KOBJ), (NULL), (N_WAIT_R_PTR), (NULL))
#endif
#ifndef kMesgQueueQueryWaitingSenders
#define kMesgQueueQueryWaitingSenders(KOBJ, N_WAIT_S_PTR)                      \
    kMesgQueueQuery((KOBJ), (NULL), (NULL), (N_WAIT_S_PTR))
#endif
#endif /* RK_CONF_MESG_QUEUE_QUERY */
#if (RK_CONF_MESG_QUEUE_OVERWRITE == ON)
/**
 * @brief           Overwrites the current message.
 *                  Only valid for single-message queues.
 * @param kobj      Queue Address
 * @param sendPtr   Message address
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_MESGQ_NOT_A_MBOX
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 */
RK_ERR kMesgQueuePostOvw(RK_MESG_QUEUE *const kobj, VOID *sendPtr);
#endif

/**
 * @brief Declares the appropriate buffer to be used
 *        by a Message Queue.
 * @param BUFNAME Name of the array.
 * @param MESG_TYPE Type of the message.
 * @param N_MESG   Number of messages
 *
 */
#ifndef RK_DECLARE_MESG_QUEUE_BUF
#define RK_DECLARE_MESG_QUEUE_BUF(BUFNAME, MESG_TYPE, N_MESG)                  \
    ULONG BUFNAME[RK_MESGQ_BUF_SIZE(MESG_TYPE, N_MESG)] K_ALIGN(4);
#endif

#if (RK_CONF_MESG_QUEUE_QUERY == ON)
#ifndef kMboxQueryMessageCount
#define kMboxQueryMessageCount(KOBJ, N_MESG_PTR)                               \
    kMesgQueueQueryMessageCount((KOBJ), (N_MESG_PTR))
#endif
#ifndef kMboxQueryWaitingReceivers
#define kMboxQueryWaitingReceivers(KOBJ, N_WAIT_R_PTR)                         \
    kMesgQueueQueryWaitingReceivers((KOBJ), (N_WAIT_R_PTR))
#endif
#ifndef kMboxQueryWaitingSenders
#define kMboxQueryWaitingSenders(KOBJ, N_WAIT_S_PTR)                           \
    kMesgQueueQueryWaitingSenders((KOBJ), (N_WAIT_S_PTR))
#endif
#ifndef kMboxQuery
#define kMboxQuery kMesgQueueQuery /* alias */
#endif
#endif /* RK_CONF_MESG_QUEUE_QUERY */
#define kMboxPost kMesgQueueSend /* alias */
#define kMboxPend kMesgQueueRecv /* alias */
#if (RK_CONF_MESG_QUEUE_RESET == ON)
#define kMboxReset kMesgQueueReset /* alias */
#endif

#ifndef RK_DECLARE_MESG_QUEUE
#define RK_DECLARE_MESG_QUEUE(QUEUE_NAME, BUFNAME, MESG_TYPE, N_MESG)\
    RK_DECLARE_MESG_QUEUE_BUF(BUFNAME, MESG_TYPE,N_MESG)\
    RK_MESG_QUEUE QUEUE_NAME;
#endif

#ifndef RK_DECLARE_MBOX
#define RK_DECLARE_MBOX(MBOX_NAME, BUFNAME, MESG_TYPE)\
    RK_DECLARE_MBOX_BUF(BUFNAME, MESG_TYPE)\
    RK_MBOX MBOX_NAME;
#endif
#endif /* RK_CONF_MESG_QUEUE */

/******************************************************************************/
/* BROADCAST MESSAGE                                                          */
/******************************************************************************/
#if (RK_CONF_BROADCAST_MESG == ON)
/**
 * BroadcastMesg copies one frame to every receiver already waiting at commit.
 * The application supplies storage for one frame of 1, 2, 4 or 8 words.
 * Later receivers wait for a subsequent send; the current frame stays occupied
 * until all selected receivers have copied it into their destination buffers.
 * This service is independent of RK_CONF_MESG_QUEUE.
 */

/**
 * @brief Initialise a zero-initialised BroadcastMesg without a priority ceiling.
 * @param kobj       Broadcast object, which must outlive all pending calls.
 * @param bufferPtr  Word-aligned frame storage, retained for the object's life.
 * @param mesgWords  Frame size in words: 1, 2, 4 or 8.
 * @return RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_INVALID_MSG_SIZE, or
 *         RK_ERR_OBJ_DOUBLE_INIT.
 */
RK_ERR kBroadcastMesgInit(RK_BROADCAST_MESG *const kobj,
                          VOID *const bufferPtr, ULONG const mesgWords);

/**
 * @brief Initialise a BroadcastMesg with an optional receiver priority ceiling.
 * @param kobj         Zero-initialised broadcast object.
 * @param bufferPtr    Word-aligned storage for mesgWords words.
 * @param mesgWords    Frame size in words: 1, 2, 4 or 8.
 * @param ceilingPrio  Highest cohort priority (smaller numbers are higher), or
 *                     RK_BROADCAST_MESG_PRIO_CEILING_NONE to disable the ceiling.
 * @return RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_INVALID_MSG_SIZE,
 *         RK_ERR_INVALID_PRIO, or RK_ERR_OBJ_DOUBLE_INIT.
 */
RK_ERR kBroadcastMesgInitCeiling(RK_BROADCAST_MESG *const kobj,
                                 VOID *const bufferPtr, ULONG const mesgWords,
                                 RK_PRIO const ceilingPrio);

/**
 * @brief Join the current task to the object's priority ceiling. Task-only.
 *        Membership protects work before and after receiving until Leave.
 *        Joining the same object again is idempotent. A task can belong to
 *        only one ceiling-enabled BroadcastMesg at a time, and its current
 *        effective priority must not be higher than that object's ceiling.
 *        Joining alone does not make the task a waiting receiver.
 *        Without a ceiling, this succeeds without changing priority or any
 *        existing ceiling membership, including membership in another object.
 * @param kobj Initialised broadcast object.
 * @return RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_OBJ_NOT_INIT,
 *         RK_ERR_INVALID_OBJ, RK_ERR_INVALID_PRIO, RK_ERR_TASK_INVALID_ST, or
 *         RK_ERR_INVALID_ISR_PRIMITIVE.
 */
RK_ERR kBroadcastMesgJoin(RK_BROADCAST_MESG *const kobj);

/**
 * @brief Leave the current task's ceiling membership. Task-only.
 *        Without a ceiling, this succeeds without changing priority or any
 *        existing ceiling membership, including membership in another object.
 *        Other active priority protocols still determine its effective
 *        priority. Leaving with no membership succeeds. For a ceiling-enabled
 *        object, membership in another object returns RK_ERR_TASK_INVALID_ST.
 * @param kobj Initialised broadcast object.
 * @return RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_OBJ_NOT_INIT,
 *         RK_ERR_INVALID_OBJ, RK_ERR_TASK_INVALID_ST, or
 *         RK_ERR_INVALID_ISR_PRIMITIVE.
 */
RK_ERR kBroadcastMesgLeave(RK_BROADCAST_MESG *const kobj);

/**
 * @brief Send immediately to all waiting receivers, requiring at least one.
 *        Success commits the frame; it does not wait for receiver processing.
 *        Task fanout runs inline under scheduler protection, with interrupts
 *        permitted between receiver transitions. Only multi-receiver ISR
 *        fanout is deferred to PostProcSysTask. Failure to reserve that job
 *        leaves the frame, waiters, and their timeouts unchanged.
 * @param kobj      Initialised broadcast object.
 * @param sendPtr   Source containing mesgWords words, valid until return.
 * @param nRecvPtr  Optional committed-recipient count; cleared on failure.
 * @return RK_ERR_SUCCESS, RK_ERR_BUFFER_EMPTY (no waiting receivers),
 *         RK_ERR_BUFFER_FULL (receivers waiting but frame occupied),
 *         RK_ERR_NOWAIT (ISR deferred queue full), RK_ERR_OBJ_NULL,
 *         RK_ERR_OBJ_NOT_INIT, or RK_ERR_INVALID_OBJ.
 */
RK_ERR kBroadcastMesgSend(RK_BROADCAST_MESG *const kobj,
                          VOID const *const sendPtr, UINT *const nRecvPtr);

/**
 * @brief Wait for a receiver threshold and a free frame, then broadcast.
 *        Sends to all waiting receivers, including those beyond the minimum.
 *        Finite retries retain one deadline. ISR callers must use RK_NO_WAIT.
 *        A sender receives no automatic boost from the receiver ceiling.
 * @param kobj          Initialised broadcast object.
 * @param sendPtr       Source containing mesgWords words, unchanged until return.
 * @param minReceivers  Required waiting receivers, from 1 through RK_NTHREADS.
 * @param timeout       RK_NO_WAIT, RK_WAIT_FOREVER, or bounded ticks.
 * @param nRecvPtr      Optional committed-recipient count; cleared on failure.
 * @return RK_ERR_SUCCESS, RK_ERR_BUFFER_EMPTY (threshold not met),
 *         RK_ERR_BUFFER_FULL (threshold met but frame occupied), RK_ERR_TIMEOUT,
 *         RK_ERR_NOWAIT (ISR deferred queue full), RK_ERR_OBJ_NULL,
 *         RK_ERR_OBJ_NOT_INIT, RK_ERR_INVALID_OBJ, RK_ERR_INVALID_PARAM,
 *         RK_ERR_INVALID_TIMEOUT, or RK_ERR_INVALID_ISR_PRIMITIVE.
 */
RK_ERR kBroadcastMesgSendWaitN(RK_BROADCAST_MESG *const kobj,
                               VOID const *const sendPtr,
                               UINT const minReceivers, RK_TICK const timeout,
                               UINT *const nRecvPtr);

/**
 * @brief Wait for a broadcast and copy its frame into receiver-owned storage.
 *        A receiver must be waiting when the send commits. RK_NO_WAIT always
 *        reports empty and does not join the ceiling. A blocking non-member
 *        joins lazily and leaves before returning on success or timeout;
 *        explicit membership survives both outcomes. Selection by a send cancels
 *        the receiver's timeout; delayed dispatch cannot turn it into a timeout.
 * @param kobj      Initialised broadcast object.
 * @param recvPtr   Destination for mesgWords words, valid until return.
 * @param timeout   RK_NO_WAIT, RK_WAIT_FOREVER, or bounded ticks. ISR callers
 *                  may only use RK_NO_WAIT, which reports RK_ERR_BUFFER_EMPTY.
 * @return RK_ERR_SUCCESS, RK_ERR_BUFFER_EMPTY, RK_ERR_TIMEOUT, RK_ERR_OBJ_NULL,
 *         RK_ERR_OBJ_NOT_INIT, RK_ERR_INVALID_OBJ, RK_ERR_INVALID_PRIO,
 *         RK_ERR_TASK_INVALID_ST, RK_ERR_INVALID_TIMEOUT, or
 *         RK_ERR_INVALID_ISR_PRIMITIVE.
 */
RK_ERR kBroadcastMesgRecv(RK_BROADCAST_MESG *const kobj,
                          VOID *const recvPtr, RK_TICK const timeout);

/**
 * @brief Snapshot receiver, sender, and outstanding-delivery counts.
 *        Each output is optional, but at least one must be supplied.
 * @param kobj              Initialised broadcast object.
 * @param waitingReceivers  Receivers not yet committed to a frame.
 * @param waitingSenders    Senders waiting for receivers or frame availability.
 * @param activeReceivers   Committed recipients that have not copied the frame,
 *                          including deferred and ready recipients.
 * @return RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_OBJ_NOT_INIT, or
 *         RK_ERR_INVALID_OBJ.
 */
RK_ERR kBroadcastMesgQuery(RK_BROADCAST_MESG const *const kobj,
                           UINT *const waitingReceivers,
                           UINT *const waitingSenders,
                           UINT *const activeReceivers);

#if (RK_CONF_DYNAMIC_OBJECTS == ON)
/**
 * @brief Allocate a BroadcastMesg control block from its fixed object pool.
 *        Requires kObjPartitionsInit(). The caller owns the frame storage.
 *        Controlled by RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX. Not an ISR operation.
 * @param handlePtr    Receives the handle on success; cleared on failure.
 * @param bufferPtr    Word-aligned storage that must outlive the object.
 * @param mesgWords    Frame size in words: 1, 2, 4 or 8.
 * @param ceilingPrio  Cohort ceiling, or RK_BROADCAST_MESG_PRIO_CEILING_NONE.
 * @return RK_ERR_SUCCESS, RK_ERR_MEM_EMPTY, RK_ERR_OBJ_NULL, RK_ERR_OBJ_NOT_INIT,
 *         RK_ERR_INVALID_MSG_SIZE, RK_ERR_INVALID_PRIO, or
 *         RK_ERR_INVALID_ISR_PRIMITIVE.
 */
RK_ERR kBroadcastMesgCreate(RK_BROADCAST_MESG_HANDLE *const handlePtr,
                            VOID *const bufferPtr, ULONG const mesgWords,
                            RK_PRIO const ceilingPrio);

/**
 * @brief Return an idle dynamic BroadcastMesg control block to its fixed pool.
 *        Rejects waiting or active receivers, waiting senders, retained calls,
 *        and ceiling memberships. The frame storage belongs to the caller.
 *        Only objects created by kBroadcastMesgCreate() are accepted. Task-only.
 * @param handlePtr Handle to destroy; cleared on success and preserved on error.
 * @return RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_OBJ_NOT_INIT,
 *         RK_ERR_INVALID_OBJ, RK_ERR_MEM_FREE, RK_ERR_TASK_INVALID_ST, or
 *         RK_ERR_INVALID_ISR_PRIMITIVE.
 */
RK_ERR kBroadcastMesgDestroy(RK_BROADCAST_MESG_HANDLE *const handlePtr);
#endif /* RK_CONF_DYNAMIC_OBJECTS */

/**
 * @brief Frame size in words, rounded up. The result must be 1, 2, 4 or 8;
 *        source and destination buffers must provide that full rounded size.
 */
#ifndef RK_BROADCAST_MESG_SIZE
#define RK_BROADCAST_MESG_SIZE(TYPE) RK_TYPE_SIZE_POW2_WORDS(TYPE)
#endif

/**
 * @brief Declare a BroadcastMesg object and aligned storage for one frame.
 * @param NAME    Name of the broadcast object.
 * @param BUFFER  Name of the frame-storage array.
 * @param TYPE    Message type, rounded with RK_BROADCAST_MESG_SIZE().
 */
#ifndef RK_DECLARE_BROADCAST_MESG
#define RK_DECLARE_BROADCAST_MESG(NAME, BUFFER, TYPE)                          \
    ULONG BUFFER[RK_BROADCAST_MESG_SIZE(TYPE)] K_ALIGN(4);                     \
    RK_BROADCAST_MESG NAME;
#endif
#endif /* RK_CONF_BROADCAST_MESG */

/******************************************************************************/
/* ASYNCHRONOUS MESSAGE ENDPOINT                                              */
/******************************************************************************/
#if (RK_CONF_ASYNCH_MESG == ON)
/**
 * Asynchronous messaging uses task-bound RK_MESG_ENDPOINT objects.
 * An endpoint holds the inbox, ownership list, and allocation/receive wait
 * state outside the TCB. Each participating task supplies an endpoint, including
 * tasks that only allocate and send messages. Delivery uses task handles;
 * endpoint names are optional diagnostic labels set with kTraceNameObject().
 * Messages are fixed-size blocks allocated from an application-provided memory
 * partition. kMesgAlloc() can wait for pool availability. kMesgSend()
 * transfers ownership of an allocated message to a task endpoint without
 * blocking for receiver queue space. The receiver obtains the message pointer
 * with kMesgWait() and returns it to the originating pool with kMesgFree().
 */

/**
 * @brief initialise and bind an asynchronous-message endpoint to one task.
 *        The object must initially be zero-initialised and remain alive until
 *        kMesgEndpointDestroy() succeeds or its task is terminated. A task and
 *        an object can each have only one binding. Receive endpoints cannot
 *        coexist with a synchronous-channel binding; send-only endpoints can.
 * @param kobj       Application-provided endpoint storage.
 * @param taskHandle Task that will allocate/send and optionally receive.
 * @param mode       RK_MESG_SEND_ONLY or RK_MESG_SEND_RECV.
 * @return           Successful:
 *                                   RK_ERR_SUCCESS
 *                   Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 *                                   RK_ERR_HAS_OWNER
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kMesgEndpointInit(RK_MESG_ENDPOINT *const kobj,
                        RK_TASK_HANDLE const taskHandle,
                        RK_OPTION const mode);

/**
 * @brief Detach an idle endpoint and release its application-provided storage.
 *        Queued/owned messages and pending receive/allocation waits prevent
 *        destruction. No storage is freed by the kernel.
 * @return RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_OBJ_NOT_INIT,
 *         RK_ERR_INVALID_OBJ, RK_ERR_HAS_OWNER, or
 *         RK_ERR_INVALID_ISR_PRIMITIVE.
 */
RK_ERR kMesgEndpointDestroy(RK_MESG_ENDPOINT *const kobj);

/**
 * @brief initialise a pool for fixed-size direct messages.
 *
 *        Pass RK_MESG_PRIO_CEILING_NONE when the pool does not need priority
 *        ceiling. Otherwise, tasks whose current effective priority is higher
 *        than ceilingPrio are rejected with RK_ERR_INVALID_PRIO when they would
 *        acquire ownership of a pool message. Admitted tasks run no lower than
 *        ceilingPrio while they own at least one message from this pool or wait
 *        to allocate from this pool, until ownership is transferred, the message
 *        is freed, or the allocation wait ends.
 *
 * @param poolPtr       Memory partition object used as the message pool.
 * @param memPoolPtr    Aligned backing storage.
 * @param payloadBytes  Payload bytes available after the RK_MESG header.
 * @param nMesg         Number of message blocks in the pool.
 * @param ceilingPrio   Highest priority required while owning or waiting to
 *                      allocate pool messages, or RK_MESG_PRIO_CEILING_NONE.
 *                      Lower numeric RK_PRIO values represent higher scheduler
 *                      priorities.
 * @return              RK_ERR_SUCCESS, RK_ERR_INVALID_PARAM, or
 *                      RK_ERR_INVALID_PRIO.
 */
RK_ERR kMesgPoolInit(RK_MEM_PARTITION *const poolPtr,
                     VOID *const memPoolPtr,
                     ULONG const payloadBytes,
                     ULONG const nMesg,
                     RK_PRIO const ceilingPrio);

/**
 * @brief Allocate one message from an asynchronous-message pool.
 *        Task callers must have an initialised messaging endpoint in either
 *        mode. Non-blocking allocation before dispatch and from an ISR needs
 *        no endpoint and leaves the message without a task owner.
 *        ISR callers may only use RK_NO_WAIT, and only on pools with priority
 *        ceiling disabled.
 * @param poolPtr      Message pool initialised with kMesgPoolInit().
 * @param mesgPPtr   Receives an allocated message pointer on success.
 * @param timeout      RK_NO_WAIT, RK_WAIT_FOREVER, or bounded ticks.
 * @return             Successful:
 *                                   RK_ERR_SUCCESS
 *                     Unsuccessful:
 *                                   RK_ERR_BUFFER_EMPTY
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_INVALID_PRIO
 *                     Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_MEM_SIZE
 *                                   RK_ERR_INVALID_TIMEOUT
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kMesgAlloc(RK_MEM_PARTITION *const poolPtr,
                  RK_MESG **const mesgPPtr,
                  RK_TICK const timeout);

/**
 * @brief Return an allocated or received message to its originating pool.
 */
RK_ERR kMesgFree(RK_MESG *const mesgPtr);

/**
 * @brief Return the application payload address carried by a message.
 */
VOID *kMesgPayload(RK_MESG *const mesgPtr);
VOID const *kMesgPayloadConst(RK_MESG const *const mesgPtr);

/**
 * @brief Return payload capacity in bytes for this message block.
 */
ULONG kMesgPayloadBytes(RK_MESG const *const mesgPtr);

/**
 * @brief Return the sender task handle recorded at kMesgSend().
 */
RK_TASK_HANDLE kMesgGetSenderHandle(RK_MESG const *const mesgPtr);

/**
 * @brief Return the sender task ID recorded at kMesgSend().
 * @param mesgPtr      Message with a recorded sender.
 * @param senderIDPtr  Receives the sender task ID.
 * @return             RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_INVALID_OBJ, or
 *                     RK_ERR_MESG_INVALID_STATE when no sender has been
 *                     recorded.
 */
RK_ERR kMesgGetSenderID(RK_MESG const *const mesgPtr,
                        RK_TID *const senderIDPtr);

/**
 * @brief Transfer a message to a task endpoint.
 *        On success, the sender must not touch the message again.
 * @param taskHandle Destination task with an RK_MESG_SEND_RECV endpoint.
 * @param mesgPtr    Message allocated by kMesgAlloc().
 * @return           Successful:
 *                                   RK_ERR_SUCCESS
 *                   Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_MESG_INVALID_STATE
 *                                   RK_ERR_INVALID_PRIO
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kMesgSend(RK_TASK_HANDLE const taskHandle,
                 RK_MESG *const mesgPtr);

/**
 * @brief Wait for one async direct message sent to the running task.
 *        The running task must have an RK_MESG_SEND_RECV endpoint.
 * @param fromTaskHandle RK_ANY_TASK or a specific sender task handle.
 * @param mesgPPtr     Receives the message pointer on success.
 * @param timeout        RK_NO_WAIT, RK_WAIT_FOREVER, or bounded ticks.
 * @return               Successful:
 *                                   RK_ERR_SUCCESS
 *                       Unsuccessful:
 *                                   RK_ERR_BUFFER_EMPTY
 *                                   RK_ERR_TIMEOUT
 *                       Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_INVALID_TIMEOUT
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kMesgWait(RK_TASK_HANDLE const fromTaskHandle,
                 RK_MESG **const mesgPPtr,
                 RK_TICK const timeout);

#ifndef RK_MESG_BLOCK_SIZE_BYTES
#define RK_MESG_BLOCK_SIZE_BYTES(MESG_TYPE)                                   \
    ((ULONG)((sizeof(RK_MESG) + sizeof(MESG_TYPE) + RK_WORD_SIZE - 1UL) &     \
             ~(RK_WORD_SIZE - 1UL)))
#endif

#ifndef RK_MESG_POOL_WORDS
#define RK_MESG_POOL_WORDS(MESG_TYPE, N_MESG)                                 \
    ((UINT)((RK_MESG_BLOCK_SIZE_BYTES(MESG_TYPE) / RK_WORD_SIZE) * (N_MESG)))
#endif

#ifndef RK_DECLARE_MESG_POOL_BUF
#define RK_DECLARE_MESG_POOL_BUF(BUFNAME, MESG_TYPE, N_MESG)                  \
    ULONG BUFNAME[RK_MESG_POOL_WORDS(MESG_TYPE, N_MESG)] K_ALIGN(4);
#endif

#ifndef RK_DECLARE_MESG_POOL
#define RK_DECLARE_MESG_POOL(POOL_NAME, BUFNAME, MESG_TYPE, N_MESG)           \
    RK_DECLARE_MESG_POOL_BUF(BUFNAME, MESG_TYPE, N_MESG)                      \
    RK_MEM_PARTITION POOL_NAME;
#endif

#ifndef RK_MESG_PAYLOAD
#define RK_MESG_PAYLOAD(MESG_PTR, MESG_TYPE)                                  \
    ((MESG_TYPE *)kMesgPayload((MESG_PTR)))
#endif

#endif /* RK_CONF_ASYNCH_MESG */
/**
 * @note
 * A task's receive endpoint cannot coexist with a synchronous-channel binding.
 * A send-only messaging endpoint may coexist with a synchronous channel.
 */

/******************************************************************************/
/* SERVER-BOUND SYNCHRONOUS CHANNELS                                          */
/******************************************************************************/
#if (RK_CONF_SYNCH_MESG == ON)
/**
 * @brief Bind a zero-initialised, application-owned channel to its server.
 * serverHandlePtr points to an existing task handle, copied at init.
 * The channel must outlive its server binding and pending operations.
 * mode is exactly SYNCH_SEND or SYNCH_INVOCATION; combining them is invalid.
 * A task may be bound as server to at most one channel. A second binding
 * returns RK_ERR_HAS_OWNER, even in the same mode. Destroy the existing channel
 * before binding another. A server with an RK_MESG_SEND_RECV endpoint cannot
 * be bound; RK_MESG_SEND_ONLY is allowed. Callers need no binding and may have
 * either endpoint mode or their own server channel.
 * All channel operations are task-context only, including RK_NO_WAIT calls.
 * Init/destroy may also run during application initialisation.
 */
RK_ERR kChannelInit(RK_CHANNEL *const kobj,
                    RK_TASK_HANDLE const *const serverHandlePtr,
                    RK_OPTION const mode);

/**
 * @brief Unbind an idle channel so its storage or server may be released.
 * Returns RK_ERR_CHANNEL_BUSY while an operation is pending, an invocation is
 * active/abandoned, or a woken task has not yet returned from its operation.
 * A server cannot be destroyed while bound; a caller is retained only while
 * its transaction is pending, including an abandoned invocation.
 */
RK_ERR kChannelDestroy(RK_CHANNEL *const kobj);

/**
 * @brief Send on a SYNCH_SEND channel from any task other than its server.
 * Success means the receiver copied mesgBytes into receiver-owned storage.
 * mesgPtr is non-NULL; mesgBytes is non-zero and a multiple of RK_WORD_SIZE.
 * RK_NO_WAIT succeeds only if the receiver is already waiting with adequate
 * capacity. Otherwise it returns RK_ERR_NOWAIT. A finite timeout covers the
 * entire rendezvous. The source storage must remain valid until return.
 * The channel holds one transaction; another sender gets RK_ERR_CHANNEL_BUSY
 * until the pending sender returns from its operation.
 */
RK_ERR kChannelSend(RK_CHANNEL *const kobj, VOID const *const mesgPtr,
                    ULONG const mesgBytes, RK_TICK const timeout);

/**
 * @brief Receive on a SYNCH_SEND channel; only the bound receiver may call.
 * recvPtr is non-NULL; capacity is non-zero and a multiple of RK_WORD_SIZE.
 * bytesPtr optionally receives the actual copied length. An oversized queued
 * message returns RK_ERR_INVALID_MSG_SIZE without consuming it. An oversized
 * send to a waiting receiver fails and leaves that receiver waiting.
 */
RK_ERR kChannelRecv(RK_CHANNEL *const kobj, VOID *const recvPtr,
                    ULONG const capacity, ULONG *const bytesPtr,
                    RK_TICK const timeout);

/**
 * @brief Invoke the receiver of a SYNCH_INVOCATION channel.
 * Any task other than the server may call. attrPtr supplies non-NULL request/reply
 * buffers, non-zero word-multiple reqBytes/replyMaxBytes, and an optional
 * actual reply length destination. The caller remains blocked through accept
 * until reply, or until its timeout expires. RK_NO_WAIT is invalid.
 * A caller that times out after accept cannot start another send/call until
 * the server closes the abandoned invocation with kChannelReply().
 * Another caller gets RK_ERR_CHANNEL_BUSY while the channel is occupied.
 */
RK_ERR kChannelCall(RK_CHANNEL *const kobj,
                    RK_CHANNEL_ATTR const *const attrPtr,
                    RK_TICK const timeout);

/**
 * @brief Accept an invocation and copy the request into recvPtr.
 * Only the bound receiver may call. capacity is an explicit, non-zero,
 * word-multiple buffer bound. Oversized requests remain queued for retry.
 * An invocation still in progress or abandoned returns RK_ERR_SYNCH_CALL_BUSY.
 * The queued caller donates priority to its receiver. After accept, the
 * receiver adopts the accepted caller's priority, which may raise or lower it
 * until the caller resumes in kChannelCall() to receive the reply or times out.
 */
RK_ERR kChannelAccept(RK_CHANNEL *const kobj,
                      RK_CHANNEL_CALL_DATA *const callPtr,
                      VOID *const recvPtr, ULONG const capacity,
                      ULONG *const reqBytesPtr, RK_TICK const timeout);

/**
 * @brief Reply using the channel and transaction identity returned by accept.
 * replyBytes may be zero (replyPtr may then be NULL); otherwise the length is
 * a word multiple and no larger than the caller's reply capacity. An empty
 * reply completes the invocation successfully without a response payload.
 * Payload, length, and timeout cancellation commit before the caller is released.
 * The server waits for the caller to resume in kChannelCall(). Caller receipt
 * restores the server's effective priority and releases kChannelReply().
 * An active reply with interrupts disabled returns RK_ERR_TASK_INVALID_ST.
 * If the caller timed out after accept, this closes the abandoned invocation
 * without copying a reply. A stale or already completed call is rejected.
 * Tasks owning mutexes cannot send, receive, call, accept, or reply.
 */
RK_ERR kChannelReply(RK_CHANNEL_CALL_DATA const *const callPtr,
                     VOID const *const replyPtr, ULONG const replyBytes);
#endif /* RK_CONF_SYNCH_MESG */

/******************************************************************************/
/* KERNEL TRACE CONSOLE                                                       */
/******************************************************************************/
#if (RK_CONF_TRACE == ON)
/**
 * @brief Start the UART-backed kernel trace console task.
 *
 *        The console reads characters with kTraceUartGetc(). The platform UART
 *        backend should enable RX interrupts with kTraceUartRxEnable(), buffer
 *        received characters in the UART ISR, then call
 *        kTraceInputSignalFromISR() so the trace task wakes by task event.
 *        Applications must provide those UART hooks when the weak defaults are
 *        not sufficient.
 *        The console prompt accepts:
 *
 *        top           Task run count, CPU/window, priority, stack watermark,
 *                      and events.
 *        list kobjects Registered trace objects and last recorded operation.
 *        list kmesg    Registered message-passing objects, including Exchanges.
 *        list kipc     Task-backed Synchronous/Invocation and Asynchronous
 *                      Direct Message endpoint and wait state; SVEF/SVNOM show
 *                      server/receiver effective/nominal priority.
 *        list ksema    Registered semaphores and mutexes.
 *        list kmem     Registered memory partitions.
 *        list ksleepq  Sleep queue state.
 *        list kmrm     Most-recent-message state.
 *        list ktimers  Application timer state.
 *        list ktimerq  Raw application timer delta list.
 *        hist [name]   Operation history for one named object, or all objects.
 *        hist task/X   Priority-change history for task name or TID X.
 *        history ...   Alias for hist.
 *        dump [frames] Flush buffered KTRACE_FRAME records to trace output.
 *        help          Command summary.
 *
 *        When a trace history ring overwrites an old record, the evicted record
 *        is queued to the trace task and passed to kTraceOverflowPersist().
 *        By default that hook buffers `KTRACE_FRAME` hex records so the trace
 *        console is not flooded; the `dump` command flushes those records to
 *        the trace output. Targets can set RK_CONF_TRACE_FRAME_STDOUT to ON for
 *        immediate printing, or override the weak hook with a board-specific
 *        flash append routine.
 *
 * @return RK_ERR_SUCCESS on success. If trace was already started, the call is
 *         idempotent and also returns RK_ERR_SUCCESS. Otherwise returns the
 *         kTaskInit() error for the trace console task.
 */
RK_ERR kTraceInit(VOID);

/**
 * @brief Poll the trace UART input and execute complete console commands.
 *
 *        kTraceInit() creates a task that calls this function when UART RX
 *        signals its task event. kTracePoll() remains public for applications
 *        that want to drain trace input from their own service loop.
 */
VOID kTracePoll(VOID);

/**
 * @brief Wake the trace console task after UART RX input is buffered.
 *
 *        This function is ISR-safe when a trace task exists because it signals
 *        that task explicitly with a task event. It is a no-op before
 *        kTraceInit() creates the trace task.
 */
VOID kTraceInputSignalFromISR(VOID);

/**
 * @brief Attach a short user name to a registered kernel object.
 *
 *        The name is stored in the object's objName field and truncated to fit
 *        RK_NAME_SIZE, including the trailing NUL. Use kTraceNameObject() as the
 *        public convenience macro:
 *
 *        kTraceNameObject(&queue, "UartQ");
 *
 * @param objPtr  Pointer to an initialised traceable kernel object.
 * @param namePtr NUL-terminated name string.
 * @return RK_ERR_SUCCESS on success, RK_ERR_OBJ_NULL for NULL parameters, or
 *         RK_ERR_INVALID_OBJ if the object is not traceable/registered.
 */
RK_ERR kTraceObjectNameSet(VOID *const objPtr, CHAR const *const namePtr);

/**
 * @brief Record one operation in an object's circular trace history.
 *
 *        This is mainly used by kernel object implementations. Application code
 *        normally only names objects and reads snapshots/history. The record
 *        stores the current tick, running task TID, operation, return code, and
 *        one operation-specific numeric value. Trace operations ending in `_BLOCK`
 *        identify the operation that suspended the running task.
 *
 * @param objPtr Pointer to the registered object.
 * @param op     Operation code.
 * @param result Return/error code associated with the operation.
 * @param value  Operation-specific value, such as queue depth or timer delay.
 */
VOID kTraceRecordObject(VOID *const objPtr, RK_TRACE_OP const op,
                        RK_ERR const result, ULONG const value);

/**
 * @brief Record one effective-priority change for a task.
 *
 *        Kernel priority-inheritance/adoption code calls this after changing
 *        taskHandle->priority. The counter is surfaced by the trace `top`
 *        command, and the detailed circular history is surfaced by
 *        `hist task/<name>` or `hist task/<tid>`.
 *
 * @param taskHandle  Task whose effective priority changed.
 * @param oldPriority Previous effective priority.
 * @param newPriority New effective priority.
 */
VOID kTraceRecordTaskPrio(RK_TASK_HANDLE const taskHandle,
                          RK_PRIO const oldPriority,
                          RK_PRIO const newPriority);

/**
 * @brief Record one periodic-task overrun trace event.
 *
 *        Release overruns come from kSleepRelease() when one or more release
 *        slots were missed. Until overruns come from kSleepUntil() when the
 *        anchored release time has already elapsed. The default trace hook
 *        emits these records as buffered `KTRACE_FRAME` events so the timeline
 *        report can show when each task overran and whether it came from
 *        Release or Until.
 *
 * @param kind    RK_TRACE_OVERRUN_RELEASE or RK_TRACE_OVERRUN_UNTIL.
 * @param period  Period requested by the task.
 * @param lateBy  Ticks late at the overrun point.
 * @param skipped Release slots skipped; zero for Until.
 */
VOID kTraceRecordTaskOverrun(RK_TRACE_OVERRUN_KIND const kind,
                             RK_TICK const period, RK_TICK const lateBy,
                             ULONG const skipped);

/**
 * @brief Persist one deferred trace event from trace task context.
 *
 *        This weak hook is called after a trace record has been copied into the
 *        trace backlog. It does not run in the trace hot path. By default it
 *        buffers hex-encoded binary `KTRACE_FRAME` records; the trace `dump`
 *        command prints them so `make qemu > out.log` captures overflow and
 *        task-overrun history without flooding the console during normal use.
 *        Set RK_CONF_TRACE_FRAME_STDOUT to ON for immediate printing, or
 *        override this function to use a board-specific flash append routine.
 *
 * @param infoPtr Deferred object, task-priority, or task-overrun record.
 */
VOID kTraceOverflowPersist(RK_TRACE_OVERFLOW_INFO const *const infoPtr);

/**
 * @brief Copy the current task trace snapshot into a user buffer.
 *
 *        eventCurr is the task's current event register. eventReq/eventOpt
 *        describe the currently wanted event mask and ANY/ALL mode only while
 *        the task status is RK_SLEEPING_EV_FLAG; otherwise eventReq is 0 and
 *        eventOpt is 0. stackFirstPtr/stackLastPtr bound the task stack buffer.
 *        stackLowWaterPtr is derived from the stack paint pattern and points to
 *        the lowest stack word observed as used.
 *
 * @param infoPtr Destination array.
 * @param maxInfo Number of entries available in infoPtr.
 * @return Number of entries written.
 */
UINT kTraceTaskSnapshot(RK_TRACE_TASK_INFO *const infoPtr, UINT const maxInfo);

/**
 * @brief Copy message-passing object state into a user buffer.
 *
 *        Includes registered Exchanges, message queues, BroadcastMesg objects,
 *        synchronous channels, and asynchronous-message endpoints when enabled.
 *        Endpoint capacity is zero because pool availability bounds its inbox.
 *
 * @param infoPtr Destination array.
 * @param maxInfo Number of entries available in infoPtr.
 * @return Number of entries written.
 */
#if ((RK_CONF_BROADCAST_MESG == ON) || (RK_CONF_MESG_QUEUE == ON) || \
     (RK_CONF_EXCHG == ON) || (RK_CONF_SYNCH_MESG == ON) || \
     (RK_CONF_ASYNCH_MESG == ON))
UINT kTraceMesgSnapshot(RK_TRACE_OBJECT_INFO *const infoPtr,
                        UINT const maxInfo);
#endif

/**
 * @brief Copy semaphore and mutex state into a user buffer.
 *
 * @param infoPtr Destination array.
 * @param maxInfo Number of entries available in infoPtr.
 * @return Number of entries written.
 */
#if ((RK_CONF_SEMAPHORE == ON) || (RK_CONF_MUTEX == ON))
UINT kTraceSemaSnapshot(RK_TRACE_SYNC_INFO *const infoPtr, UINT const maxInfo);
#endif

/**
 * @brief Copy application timer state into a user buffer.
 *
 *        remainingTicks is the remaining delta-list time from now, including
 *        any initial phase still pending. phase reports the configured initial
 *        phase value.
 *
 * @param infoPtr Destination array.
 * @param maxInfo Number of entries available in infoPtr.
 * @return Number of entries written.
 */
#if (RK_CONF_CALLOUT_TIMER == ON)
UINT kTraceTimerSnapshot(RK_TRACE_TIMER_INFO *const infoPtr,
                         UINT const maxInfo);
#endif

/**
 * @brief Copy an object's operation history into a user buffer.
 *
 *        The newest records are returned first. The maximum available depth is
 *        RK_CONF_TRACE_RECORD_DEPTH.
 *
 * @param objPtr  Pointer to the registered object.
 * @param infoPtr Destination array.
 * @param maxInfo Number of entries available in infoPtr.
 * @return Number of entries written.
 */
UINT kTraceRecordSnapshot(VOID *const objPtr,
                          RK_TRACE_RECORD_INFO *const infoPtr,
                          UINT const maxInfo);

/**
 * @brief Copy a task's effective-priority change history into a user buffer.
 *
 *        Records are returned oldest first. The maximum available depth is
 *        RK_CONF_TRACE_RECORD_DEPTH.
 *
 * @param taskHandle Target task.
 * @param infoPtr    Destination array.
 * @param maxInfo    Number of entries available in infoPtr.
 * @return Number of entries written.
 */
UINT kTraceTaskPrioSnapshot(RK_TASK_HANDLE const taskHandle,
                            RK_TRACE_PRIO_RECORD_INFO *const infoPtr,
                            UINT const maxInfo);

/**
 * @brief Public name helper for kTraceObjectNameSet().
 *
 * @param OBJ_PTR  Pointer to an initialised traceable kernel object.
 * @param NAME_PTR NUL-terminated object name.
 * @return See kTraceObjectNameSet().
 */
#ifndef kTraceNameObject
#define kTraceNameObject(OBJ_PTR, NAME_PTR)                                    \
    kTraceObjectNameSet((VOID *)(OBJ_PTR), (NAME_PTR))
#endif
#endif /* RK_CONF_TRACE */

/******************************************************************************/
/* MOST-RECENT MESSAGE PROTOCOL                                               */
/******************************************************************************/
#if (RK_CONF_MRM == ON)
/**
 * @brief               Initialise a MRM Control Block
 * Call from the publishing task: successful initialisation records the caller
 * as the publisher. kMRMCreate() records its caller through this same path.
 * This owner is fixed for the object's lifetime.
 * @param kobj          Pointer to a MRM Control Block
 * @param mrmPoolPtr    Pool of MRM buffers
 * @param mesgPoolPtr   Pool of message buffers (to be attached to a MRM Buffer)
 * @param nBufs         Number of MRM Buffers (that is the same as the number
 *                  of messages)
 * @param dataSizeWords Size of a Messsage within a MRM (in WORDS)
 * @return              Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kMRMInit(RK_MRM *const kobj, RK_MRM_BUF *const mrmPoolPtr,
                VOID *mesgPoolPtr, ULONG const nBufs,
                ULONG const dataSizeWords);
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
RK_ERR kMRMCreate(RK_MRM_HANDLE *const mrmHandlePtr,
                  RK_MRM_BUF *const mrmPoolPtr,
                  VOID *mesgPoolPtr, ULONG const nBufs,
                  ULONG const dataSizeWords);
/**
 * @brief Destroy a dynamic MRM after all readers and reservations are released.
 * With RK_CONF_ERR_CHECK enabled, only its creating task may destroy it;
 * another caller receives RK_ERR_INVALID_OWNER and the handle is preserved.
 */
RK_ERR kMRMDestroy(RK_MRM_HANDLE *const mrmHandlePtr);
#endif

/**
 * @brief       Reserve a private MRM buffer for the next publish operation.
 * @param kobj  Pointer to a MRM Control Block.
 *
 * The returned buffer is owned by the MRM service and is not visible to readers
 * until kMRMPublish() makes it current.
 * With RK_CONF_ERR_CHECK enabled, only the task recorded at initialisation may
 * reserve a buffer.
 *
 * @return      Pointer to a reserved MRM Buffer, or NULL if none is available.
 */
RK_MRM_BUF *kMRMReserve(RK_MRM *const kobj);

/**
 * @brief           Copies a message into a MRM and makes it the
 * most recent message.
 * @param kobj      Pointer to a MRM Control Block
 * @param bufPtr    Pointer returned by kMRMReserve().
 * @param dataPtr   Pointer to the message to be published.
 * With RK_CONF_ERR_CHECK enabled, a caller other than the publisher recorded
 * at initialisation returns RK_ERR_INVALID_OWNER without changing the MRM or
 * copying the payload.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_MEM_FREE
 *                                   RK_ERR_INVALID_OWNER
 */
RK_ERR kMRMPublish(RK_MRM *const kobj, RK_MRM_BUF *const bufPtr,
                   VOID const *dataPtr);

/**
 * @brief           Receives the most recent published message
 * within a MRM Block.
 * @param kobj      Pointer to a MRM Control Block
 * @param getMesgPtr   Pointer to where the message will be copied.
 *
 * The selected current buffer is pinned before the payload copy starts. The
 * caller must later release the returned buffer with kMRMUnget().
 *
 * @return          Pointer to the MRM from which message was
 * retrieved (to be used afterwards on kMRMUnget()).
 */
RK_MRM_BUF *kMRMGet(RK_MRM *const kobj, VOID *const getMesgPtr);

/**
 * @brief           Releases a MRM Buffer which message has been
 * consumed.
 * @param kobj      Pointer to a MRM Control Block
 * @param bufPtr    Pointer to the MRM Buffer (returned by kMRMGet())
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_NOT_INIT
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_MEM_FREE
 */
RK_ERR kMRMUnget(RK_MRM *const kobj, RK_MRM_BUF *const bufPtr);

#endif

#if (RK_CONF_CALLOUT_TIMER == ON)
/******************************************************************************/
/* APPLICATION TIMER                                                          */
/******************************************************************************/
/**
 * @brief Initialises and arms an application timer.
 *        The first expiry is ordered by phase + countTicks. A fired one-shot
 *        timer remains initialised but inactive; there is no public rearm API.
 * @param kobj  Timer Object address
 * @param phase Initial phase delay; does not apply to reloads.
 * @param countTicks Period/expiry delay in ticks. Must be non-zero.
 * @param funPtr Callout Function when it expires (callback)
 * @param argsPtr Generic pointer to callout arguments
 * @param reload RK_TIMER_RELOAD for reloading after timer-out.
 *               RK_TIMER_ONESHOT for an one-shot

 * @return       Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kTimerInit(RK_TIMER *const kobj, const RK_TICK phase,
                  const RK_TICK countTicks, const RK_TIMER_CALLOUT funPtr,
                  VOID *argsPtr, const RK_OPTION reload);
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
RK_ERR kTimerCreate(RK_TIMER_HANDLE *const timerHandlePtr,
                    RK_TICK const phase,
                    RK_TICK const countTicks,
                    RK_TIMER_CALLOUT const funPtr,
                    VOID *const argsPtr, RK_OPTION const reload);
RK_ERR kTimerDestroy(RK_TIMER_HANDLE *const timerHandlePtr);
#endif

/**
 * @brief       Cancel an initialised timer. Cancelling an inactive one-shot is
 *              a successful no-op.
 * @param kobj  Timer object address
 * @return      Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_ERROR
 */
RK_ERR kTimerCancel(RK_TIMER *const kobj);
#endif

/******************************************************************************/
/* SLEEP AND OTHER TIME RELATED                                               */
/******************************************************************************/
/**
 * @brief       Put the current task to sleep for a number of ticks.
 *              Task switches to SLEEPING state.
 *              This is a relative delay and is not suitable for periodic
 *              tasks because execution time and release jitter accumulate
 *              across iterations. Use kSleepPeriodic()/kSleepRelease() for
 *              static tasks or kSleepUntil() for static or dynamic tasks.
 * @param ticks Number of ticks to sleep
 * @return      Successful:
 *                                   RK_ERR_SUCCESS
 *                   Errors:
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   RK_ERR_TASK_INVALID_ST
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kSleepDelay(const RK_TICK ticks);
#define kSleep(t) kSleepDelay(t)

#if (RK_CONF_SLEEP_RELEASE == ON)
/**
 * @brief     Suspends and releases a static task periodically, compensating for
 *          drifts and locking phase. Lateness smaller than 1 period
 *          will shorten the time until the next activation, so
 *          phase is kept constant accross calls.
 *          Overruns higher than 1 period cannot be compensated, and
 *          are skipped. Release is scheduled to the next valid time
 *          slot.
 *          Set priorities accordingly.
 *
 * @details
 *          Only tasks created with kTaskInit() may use this service or its
 *          kSleepPeriodic() alias. Tasks created with kTaskSpawn() are rejected
 *          with RK_ERR_INVALID_OBJ even when error checking is disabled.
 *          Dynamic tasks should use kSleepUntil() with a local time anchor.
 *
 *          Tasks are kept aligned to a phase grid:
 *          ..., kP | (k+1)P | (k+2)P | ...
 *
 *          If the activation supposed to happen on (k+1)P slot
 *          drifts within the (k+2)P,
 *          task will not execute until somewhere in (k+3)P.
 *          Each skipped release records a task overrun event and increments
 *          the task overrun counter shown by trace `top`.
 *
 *
 * @param   period period in ticks
 * @return  Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_INVALID_PARAM
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   RK_ERR_INVALID_OBJ (dynamic task)
 */
RK_ERR kSleepRelease(RK_TICK const period);
#ifndef kSleepPeriodic
#define kSleepPeriodic(t) kSleepRelease(t)
#endif
#endif

#if (RK_CONF_SLEEP_UNTIL == ON)
/**
 * @brief     Suspends a task so it is released periodically.
 *          Differently from kSleepRelease, the reference is local
 *          for each task. Compensation can either shorten the time
 *          between two activations (when overrun is less than 1 period)
 *          or return RK_ERR_ELAPSED_PERIOD immediately. It does not skip.
 *          Each elapsed-period return records an Until overrun event and
 *          increments the task overrun counter shown by trace `top`.
 *
 *
 *  Example: 500 ticks periodic task
 *  @code{c}
 *
 *          VOID task(VOID* args)
 *          {
 *
 *              RK_TICK anchor = kTickGet();
 *              while(1)
 *              {
 *                  work();
 *
 *                  kSleepUntil(&anchor, 500);
 *
 *             }
 *          }
 * @endcode
 *
 * @param   period Period in ticks
 * @param   lastTickPtr Address of the anchored time reference.
 * @return  Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_ELAPSED_PERIOD
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_PARAM
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 */
RK_ERR kSleepUntil(RK_TICK *lastTickPtr, RK_TICK const period);
#endif

/**
 * @brief Gets the current number of  ticks
 * @return Global system tick value
 */
RK_TICK kTickGet(VOID);

/**
 * @brief Gets the current number of ticks
 *        in milliseconds
 * @return Global system tick value [ms]
 */
RK_TICK kTickGetMs(VOID);

/**
 * @brief   Active wait for a number of ticks. Task is not suspended.
 *          Counts only ticks observed while the caller is running; time
 *          elapsed during preemption is not accumulated.
 * @param   ticks Number of ticks for busy-wait
 * @return  Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   RK_ERR_INVALID_PARAM
 */
#if (RK_CONF_BUSY_DELAY == ON)
RK_ERR kDelay(RK_TICK const ticks);
#ifndef kBusyDelay
#define kBusyDelay(t) kDelay(t)
#endif
#endif

/******************************************************************************/
/*  MEMORY PARTITION                                                          */
/******************************************************************************/
/**
 * @brief Memory Partition Control Block Initialisation
 * @param kobj Pointer to a  control block
 * @param memPoolPtr Address of a word-aligned pool (typically declared with
 *                   RK_DECLARE_MEM_POOL()).
 * @param blkSize Size of each block in bytes; rounded up to a word internally.
 * @param numBlocks Number of blocks; must be at least 1.
 * @return                  Successful:
 *                                   RK_ERR_SUCCESS
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_OBJ_DOUBLE_INIT
 *                                   RK_ERR_INVALID_PARAM
 */
RK_ERR kMemPartitionInit(RK_MEM_PARTITION *const kobj, VOID *memPoolPtr,
                         ULONG blkSize, const ULONG numBlocks);
#ifndef RK_DECLARE_MEM_POOL
#define RK_DECLARE_MEM_POOL(TYPE, BUFNAME, N_BLOCKS)                           \
    ULONG BUFNAME[N_BLOCKS][RK_TYPE_WORD_COUNT(TYPE)] K_ALIGN(4);
#endif
/**
 * @brief Allocate memory partition from a pool
 * @param kobj Pointer to the partition pool
 * @return Address of a memory block, or NULL on failure
 */
VOID *kMemPartitionAlloc(RK_MEM_PARTITION *const kobj);

/**
 * @brief Free a memory block (Returns it to the pool)
 * @param kobj Pointer to the partition pool
 * @param blockPtr Pointer to the block to free
 * @return              Successful:
 *                                   RK_ERR_SUCCESS
 *                      Unsuccessful:
 *                                   RK_ERR_MEM_FREE       Invalid pointer,
 *                                                         misaligned pointer,
 *                                                         or double free.
 *                      Errors:
 *                                   RK_ERR_OBJ_NULL
 *                                   RK_ERR_INVALID_OBJ
 *                                   RK_ERR_OBJ_NOT_INIT
 */
RK_ERR kMemPartitionFree(RK_MEM_PARTITION *const kobj, VOID *blockPtr);

/**
 * @brief Query one property of an initialised memory partition.
 * @param kobj Partition control block address.
 * @param option Property to retrieve: RK_MEM_COUNT_FREE,
 *               RK_MEM_COUNT_TOTAL, or RK_MEM_BLKSIZE.
 * @param retPtr Receives the requested value as UINT.
 * @return RK_ERR_SUCCESS, RK_ERR_OBJ_NULL, RK_ERR_INVALID_OBJ,
 *         RK_ERR_OBJ_NOT_INIT, or RK_ERR_INVALID_PARAM.
 */
RK_ERR kMemPartitionQuery(RK_MEM_PARTITION *const kobj,
                          RK_OPTION const option,
                          UINT *const retPtr);

/******************************************************************************/
/* MISC/HELPERS                                                               */
/******************************************************************************/
/**
 * @brief Returns the kernel version.
 * @return Kernel version as an unsigned integer.
 */
unsigned int kGetVersion(void);
/**
 * @brief Generic error handler
 */
void kErrHandler(RK_FAULT fault);

/**
 * @brief Disables global interrupts
 */
RK_FORCE_INLINE
static inline VOID kDisableIRQ(VOID)
{
    RK_ASM volatile("CPSID I" : : : "memory");
}
/**
 * @brief Enables global interrupts
 */
RK_FORCE_INLINE
static inline VOID kEnableIRQ(VOID)
{
    RK_ASM volatile("CPSIE I" : : : "memory");
}
#if ((RK_CONF_SLEEP_QUEUE == ON) && (RK_CONF_MUTEX == ON) &&                  \
     (RK_CONF_CONDVAR == ON))


/**
 * @brief   Initialises a Sleep Queue ordered by urgency and Mutex with PIP
 *
 *  @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Unsuccessful:
 *                                   RK_ERR_TIMEOUT
 *                                   RK_ERR_NOWAIT
 *                                   RK_ERR_INVALID_TIMEOUT
 *                  Errors:
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   (plus propagated mutex/Sleep Queue errors)
 */

RK_ERR kCondVarInit(RK_SLEEP_QUEUE *const cv, RK_MUTEX *const mutex);
/**
 * @brief Condition Variable Wait.
 *        The caller must hold the associated mutex. Atomically releases it
 *        with respect to other tasks and sleeps on the condition queue.
 *        Reacquires the mutex with RK_WAIT_FOREVER after waking. Mutex
 *        reacquisition may extend the call past the condition-wait timeout.
 *        Expiry of a finite condition wait is a contract violation and panics
 *        after reacquiring the mutex; it does not return RK_ERR_TIMEOUT.
 *        Call in a loop that checks the predicate while holding the mutex.
 *        RK_NO_WAIT and finite timeouts above RK_MAX_PERIOD are rejected
 *        without releasing the mutex.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Unsuccessful:
 *                                   RK_ERR_INVALID_TIMEOUT
 *                  Errors:
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   (plus propagated mutex/Sleep Queue errors)
 */
RK_ERR kCondVarWait(RK_SLEEP_QUEUE *const cv, RK_MUTEX *const mutex,
                    RK_TICK timeout);
/**
 * @brief Wakes a single waiter task on a condition variable.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Unsuccessful:
 *                                   RK_ERR_EMPTY_WAITING_QUEUE
 *                  Errors:
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   (plus propagated Sleep Queue errors)
 */
RK_ERR kCondVarSignal(RK_SLEEP_QUEUE *const cv);
/**
 * @brief Wakes all waiter tasks on a condition variable.
 * @return          Successful:
 *                                   RK_ERR_SUCCESS
 *                  Unsuccessful:
 *                                   RK_ERR_EMPTY_WAITING_QUEUE
 *                  Errors:
 *                                   RK_ERR_INVALID_ISR_PRIMITIVE
 *                                   (plus propagated Sleep Queue errors)
 */
RK_ERR kCondVarBroadcast(RK_SLEEP_QUEUE *const cv);
#endif
/******************************************************************************/
/* CONVENIENCE MACROS                                                         */
/******************************************************************************/
/* Running Task Get */
extern RK_TCB *RK_gRunPtr;
/**
 * @brief Convert ticks to milliseconds
 * @param ticks Number of ticks
 * @return Equivalent number of milliseconds
 */
#ifndef RK_TICKS_TO_MS
#define RK_TICKS_TO_MS(ticks) ((ticks) * RK_TICK_INTERVAL_MS)
#endif

/**
 * @brief Convert milliseconds to ticks
 * @param ms Number of milliseconds
 * @return Equivalent number of ticks
 */
/*
making a inline function is safer given side-effects with t++
*/
static inline RK_BOOL K_MS_TO_TICKS_IS_ZERO(RK_TICK t)
{
    return ((t / RK_TICK_INTERVAL_MS) == 0U);
}

static inline RK_TICK RK_MS_TO_TICKS(RK_TICK ms)
{
    if (ms == 0U)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
#endif
        return (0U);
    }

#if (RK_CONF_ROUND_UP_MS_TO_TICKS == ON)
    if (K_MS_TO_TICKS_IS_ZERO(ms) == RK_TRUE)
    {
        return (1U);
    }
#endif

    return ((RK_TICK)(ms / RK_TICK_INTERVAL_MS));
}
/**
 * @brief Get active task ID
 */
#ifndef RK_RUNNING_TID
#define RK_RUNNING_TID (RK_gRunPtr->tid)
#endif
#ifndef RK_RUNNING_PID
#define RK_RUNNING_PID (RK_gRunPtr->tid)
#endif

/**
 * @brief Get active task effective priority
 */
#ifndef RK_RUNNING_PRIO
#define RK_RUNNING_PRIO (RK_gRunPtr->priority)
#endif

/**
 * @brief Get active task nominal (real/assigned) priority
 */
#ifndef RK_RUNNING_NOM_PRIO
#define RK_RUNNING_NOM_PRIO (RK_gRunPtr->prioNominal)
#endif
/**
 * @brief Get active task handle
 */
#ifndef RK_RUNNING_HANDLE
#define RK_RUNNING_HANDLE (kTaskGetRunningHandle())
#endif
/**
 * @brief Get active task name
 */
#ifndef RK_RUNNING_NAME
#define RK_RUNNING_NAME (kTaskGetRunningName())
#endif
/**
 * @brief Get a task ID
 * @param taskHandle Task Handle
 */
#ifndef RK_TASK_ID
#define RK_TASK_ID(taskHandle) (kTaskGetID(taskHandle))
#endif

/**
 * @brief Get a task priority
 * @param taskHandle Task Handle
 */
#ifndef RK_TASK_PRIO
#define RK_TASK_PRIO(taskHandle) (kTaskGetPrio(taskHandle))
#endif

/**
 * @brief Get the address of the task name string (CHAR*)
 * @param taskHandle Task Handle
 */
#ifndef RK_TASKNAME_PTR
#define RK_TASKNAME_PTR(taskHandle) (taskHandle->taskName)
#endif

#endif /* KAPI_H */
