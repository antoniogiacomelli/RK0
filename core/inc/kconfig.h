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
/* KERNEL CONFIGURATION FILE                                                  */
/******************************************************************************/
#ifndef RK_CONFIG_H
#define RK_CONFIG_H

/***
* @details
* The kconfig.h works more like a 'just-in-case' then a real need
* if you are using RK0 AS DISTRIBUTED
*
* The makefile already GNU GCC options that will remove code that is
* never used. So if you have a service enabled but never calls it
* the compiler will remove garbage as each function has its own
* section.
*
* @note Where it really matters
*
*  1- In macros that define ERROR CHECKING.
*     as here we are talking about trimming a functionality
*     not as switching it ON or OFF.
*
*  2- If porting RK0 to another compiler that does not support
*  the combination used in GNU GCC.
*  That's why you see some kernels with a
*  single-file per-function when trying to make it as portable
*  as possible, keeping minimal footprint.
*
* Finally, if using the kernel with GNU-GCC you can leave every
* feature ON that it will remove from the footprint what IS NEVER
* CALLED. That is explained on the first kernel blog.
*
* BUT, for ERROR CHECKING you should make it ON or OFF,
* what the build RELEASE option does.
*
*
*/

#define ON 1U
#define OFF 0U
#define RK_CONFIG_BOOL_VALID(config) (((config) == ON) || ((config) == OFF))

/******************************************************************************/
/********* CONFIGURATION DEFAULTS *********************************************/
/******************************************************************************/

/* Boolean switches build the named service when ON and omit it when OFF. */

/* Thread-Metric builds one workload per image. The IDs are defined in
 * benchmarks/benchmark_batch.c. Keep only its services and application tasks. */
#ifdef RK_THREAD_METRIC_BENCH
#ifndef RK_CONF_TRACE
#define RK_CONF_TRACE (OFF)
#endif
#define RK_CONF_DYNAMIC_TASK (OFF)
#define RK_CONF_DYNAMIC_OBJECTS (OFF)
#define RK_CONF_POSTPROC (OFF)
#define RK_CONF_WATCHDOG (OFF)
#define RK_CONF_ROUND_UP_MS_TO_TICKS (OFF)
#define RK_CONF_SLEEP_RELEASE (OFF)
#define RK_CONF_SLEEP_UNTIL (OFF)
#define RK_CONF_BUSY_DELAY (OFF)
#define RK_CONF_CALLOUT_TIMER (OFF)
#define RK_CONF_MUTEX (OFF)
#define RK_CONF_SLEEP_QUEUE (OFF)
#define RK_CONF_BARRIER (OFF)
#define RK_CONF_CONDVAR (OFF)
#define RK_CONF_MAILBOX (OFF)
#define RK_CONF_BROADCAST_MESG (OFF)
#define RK_CONF_CHANNEL (OFF)
#define RK_CONF_MRM (OFF)
#define RK_CONF_ERR_CHECK (OFF)
#define RK_CONF_FAULT (OFF)
#define RK_CONF_FAULT_PRINT_STDERR (OFF)

/* Interrupt processing (4) and synchronization (7) use semaphores. */
#define RK_CONF_SEMAPHORE ((RK_THREAD_METRIC_BENCH == 4) || (RK_THREAD_METRIC_BENCH == 7))
/* Message processing (6) uses owned asynchronous messages. */
#define RK_CONF_ASYNCH_MESG (RK_THREAD_METRIC_BENCH == 6)

/* The reporter runs alongside five scheduling workers, two interrupt
 * preemption workers, or one worker in the other cases. */
#undef RK_CONF_N_USRTASKS_MAX
#if (RK_THREAD_METRIC_BENCH == 2) || (RK_THREAD_METRIC_BENCH == 3)
#define RK_CONF_N_USRTASKS_MAX (6U)
#elif (RK_THREAD_METRIC_BENCH == 5)
#define RK_CONF_N_USRTASKS_MAX (3U)
#else
#define RK_CONF_N_USRTASKS_MAX (2U)
#endif
#endif /* RK_THREAD_METRIC_BENCH */

/***[ TARGET ARCHITECTURE *****************************************************/
/* Selects the reduced ARMv6-M implementation and its smaller default limits. */
#ifndef RK_CONF_ARMV6M
#if defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_6M) ||                    \
    defined(RK_ARCH_ARMV6M)
#define RK_CONF_ARMV6M (ON)
#else
#define RK_CONF_ARMV6M (OFF)
#endif
#endif

/******************************************************************************/
/********* 1. TASKS AND SCHEDULER *********************************************/
/******************************************************************************/

/* System-task stack sizes in words. Keep them 8-byte aligned. */
#define RK_CONF_IDLE_STACKSIZE (128)
#ifndef RK_CONF_POSTPROC
#define RK_CONF_POSTPROC (ON)
#endif
#if (RK_CONF_POSTPROC == ON)
#define RK_CONF_POSTPROC_STACKSIZE (192)
#endif

/* The watchdog is a device driver. Starting it requires an explicit request. */
#ifndef RK_CONF_WATCHDOG
#define RK_CONF_WATCHDOG (ON)
#endif

/***[ KERNEL TRACE CONSOLE ***************************************************/
/* Builds the trace task, trace records, and interactive trace console. */
#ifndef RK_CONF_TRACE
#define RK_CONF_TRACE (ON)
#endif

#if (RK_CONF_TRACE == ON)
/* Stack size, in words, reserved for the trace task. */
#ifndef RK_CONF_TRACE_STACKSIZE
#if (RK_CONF_ARMV6M == ON)
/* Snapshot commands format rows while the trace task is handling a reply. */
#define RK_CONF_TRACE_STACKSIZE (320U)
#else
#define RK_CONF_TRACE_STACKSIZE (480U)
#endif
#endif

/* Scheduler priority assigned to the trace task. */
#ifndef RK_CONF_TRACE_PRIO
#define RK_CONF_TRACE_PRIO (RK_CONF_MIN_PRIO)
#endif

/* Maximum number of kernel objects tracked by the trace registry. */
#ifndef RK_CONF_TRACE_MAX_OBJECTS
#if (RK_CONF_ARMV6M == ON)
#define RK_CONF_TRACE_MAX_OBJECTS (6U)
#else
#define RK_CONF_TRACE_MAX_OBJECTS (16U)
#endif
#endif

/* Maximum number of characters stored in one trace-console line. */
#ifndef RK_CONF_TRACE_LINE_LEN
#define RK_CONF_TRACE_LINE_LEN (32U)
#endif

/* Number of trace records retained before they are consumed. */
#ifndef RK_CONF_TRACE_RECORD_DEPTH
#if (RK_CONF_ARMV6M == ON)
#define RK_CONF_TRACE_RECORD_DEPTH (2U)
#else
#define RK_CONF_TRACE_RECORD_DEPTH (10U)
#endif
#endif

/* Extra records retained after the primary trace record buffer fills. */
#ifndef RK_CONF_TRACE_OVERFLOW_BACKLOG
#if (RK_CONF_ARMV6M == ON)
#define RK_CONF_TRACE_OVERFLOW_BACKLOG (0U)
#else
#define RK_CONF_TRACE_OVERFLOW_BACKLOG (8U)
#endif
#endif

/* Number of encoded trace frames buffered before output. */
#ifndef RK_CONF_TRACE_FRAME_BUFFER_DEPTH
#if (RK_CONF_ARMV6M == ON)
#define RK_CONF_TRACE_FRAME_BUFFER_DEPTH (0U)
#else
#define RK_CONF_TRACE_FRAME_BUFFER_DEPTH (64U)
#endif
#endif
#endif /* RK_CONF_TRACE */

/* Sends encoded trace frames to stdout in addition to the trace transport. */
#ifndef RK_CONF_TRACE_FRAME_STDOUT
#define RK_CONF_TRACE_FRAME_STDOUT (OFF)
#endif

/* Records effective-priority changes for each traced task. */
#ifndef RK_CONF_TRACE_TASK_PRIO_HISTORY
#if ((RK_CONF_TRACE == ON) && (RK_CONF_ARMV6M == OFF))
#define RK_CONF_TRACE_TASK_PRIO_HISTORY (ON)
#else
#define RK_CONF_TRACE_TASK_PRIO_HISTORY (OFF)
#endif
#endif

/***[ DYNAMIC CREATION *******************************************************/
/* Enables run-time task creation and termination from the task pool. */
#ifndef RK_CONF_DYNAMIC_TASK
#define RK_CONF_DYNAMIC_TASK (OFF)
#endif

/* Enables run-time allocation of supported kernel objects from fixed pools. */
#ifndef RK_CONF_DYNAMIC_OBJECTS
#define RK_CONF_DYNAMIC_OBJECTS (OFF)
#endif

#if (RK_CONF_DYNAMIC_OBJECTS == ON)
/* Maximum number of dynamically allocated semaphore objects. */
#ifndef RK_CONF_DYNAMIC_SEMAPHORES_MAX
#define RK_CONF_DYNAMIC_SEMAPHORES_MAX (4U)
#endif
/* Maximum number of dynamically allocated mutex objects. */
#ifndef RK_CONF_DYNAMIC_MUTEXES_MAX
#define RK_CONF_DYNAMIC_MUTEXES_MAX (4U)
#endif
/* Maximum number of dynamically allocated Sleep Queue objects. */
#ifndef RK_CONF_DYNAMIC_SLEEP_QUEUES_MAX
#define RK_CONF_DYNAMIC_SLEEP_QUEUES_MAX (4U)
#endif
/* Maximum number of dynamically allocated Mailbox objects. */
#ifndef RK_CONF_DYNAMIC_MAILBOXES_MAX
#define RK_CONF_DYNAMIC_MAILBOXES_MAX (4U)
#endif
/* Maximum number of dynamically allocated BroadcastMesg objects. */
#ifndef RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX
#define RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX (4U)
#endif

/* Maximum number of dynamically allocated callout timer objects. */
#ifndef RK_CONF_DYNAMIC_TIMERS_MAX
#define RK_CONF_DYNAMIC_TIMERS_MAX (4U)
#endif
/* Maximum number of dynamically allocated MRM objects. */
#ifndef RK_CONF_DYNAMIC_MRMS_MAX
#if (RK_CONF_ARMV6M == ON)
#define RK_CONF_DYNAMIC_MRMS_MAX (1U)
#else
#define RK_CONF_DYNAMIC_MRMS_MAX (2U)
#endif
#endif
#endif /* RK_CONF_DYNAMIC_OBJECTS */

/* Maximum number of application tasks present at the same time. */
#ifndef RK_CONF_N_USRTASKS_MAX
#define RK_CONF_N_USRTASKS_MAX (5)
#endif

/***[ CLOCK AND TIMING *******************************************************/

/** Config CPU clock in Hz; zero selects the platform-provided clock value. */
#ifndef RK_CONF_SYSCORECLK
#define RK_CONF_SYSCORECLK (0UL)
#endif


/** Config Tick Resolution
 * @note the desired resolution will be achieved if the hardware-specifc
 * constraints are well-configured; that is to say, the interrupt freq
 * must be a multiple of the tick frequency.
 *
 *
 * The best is using delays/periods that are multiples of the tick.
 * Tick frequency in Hz: 1000 = 1 ms, 500 = 2 ms, 100 = 10 ms.
 */

#ifndef RK_CONF_SYSTICK_DIV
#define RK_CONF_SYSTICK_DIV (100UL)
#endif

/**
 * Round up (ON) or down a given time in millisec that is not a multiple
 * of the ticks resolution
 *
 * ON  - Round fractional ticks upwards (ceiling).
 * OFF - Discard fractional ticks (floor).
 * e.g.:
 * At 100 Hz, 15 ms converts to 2 ticks when ON and 1 tick when OFF.
 * With rounding disabled, sub-tick durations convert to zero.
 *
 * If you are using 1KHz Tick resolution, this is meaningless, as
 * your resolution will be 1 tick = 1 millisec. Although the SysTick
 * overhead is quite low (155 cycles at the case there is no timeout
 * pending and 240 cycles when both Callout and Blocking Timeout Delta
 * Queues are checked
 *
 */

#ifndef RK_CONF_ROUND_UP_MS_TO_TICKS
#define RK_CONF_ROUND_UP_MS_TO_TICKS (OFF)
#endif
/*
 * Rounding affects relative delays, periodic release intervals and
 * finite waiting budgets. A relative delay may expire earlier than
 * the requested duration depending on the current tick phase.
 *
 * For periodic tasks, select a tick frequency that represents the
 * required periods exactly.
 */

/* Builds scheduler-start phase sleep for
static tasks through kSleepRelease(). */
#ifndef RK_CONF_SLEEP_RELEASE
#define RK_CONF_SLEEP_RELEASE (ON)
#endif

/* Builds absolute-deadline sleep through kSleepUntil(). */
#ifndef RK_CONF_SLEEP_UNTIL
#define RK_CONF_SLEEP_UNTIL (ON)
#endif

/* Builds the calibrated active-wait service kBusyDelay(). */
#ifndef RK_CONF_BUSY_DELAY
#define RK_CONF_BUSY_DELAY (ON)
#endif

/******************************************************************************/
/********* 2. APPLICATION TIMER ***********************************************/
/******************************************************************************/

/* Builds application callout timers and their deferred callbacks. */
#ifndef RK_CONF_CALLOUT_TIMER
#define RK_CONF_CALLOUT_TIMER (ON)
#endif

/******************************************************************************/
/********* 3. INTER-TASK COMMUNICATION ***************************************/
/******************************************************************************/

/*** SHARED-STATE MECHANISMS ***/
/* Builds counting and binary semaphore services. */
#ifndef RK_CONF_SEMAPHORE
#define RK_CONF_SEMAPHORE (ON)
#endif

/* Builds mutexes and the selected priority protocols. */
#ifndef RK_CONF_MUTEX
#define RK_CONF_MUTEX (ON)
#endif

/* Builds Sleep Queues for application-defined wait conditions. */
#ifndef RK_CONF_SLEEP_QUEUE
#define RK_CONF_SLEEP_QUEUE (ON)
#endif

/* Builds the reusable kernel barrier service. */
#ifndef RK_CONF_BARRIER
#define RK_CONF_BARRIER (ON)
#endif

/* Builds condition variables when mutexes and Sleep Queues are available. */
#if (RK_CONF_MUTEX == ON) && (RK_CONF_SLEEP_QUEUE == ON)
#ifndef RK_CONF_CONDVAR
#define RK_CONF_CONDVAR (ON)
#endif
#endif

/*** MESSAGE-PASSING MECHANISMS ***/

/* Builds single-slot mailboxes with optional receiver priority inheritance. */
#ifndef RK_CONF_MAILBOX
#define RK_CONF_MAILBOX (ON)
#endif

/* Independent copied broadcast, with optional priority ceilings. */
#ifndef RK_CONF_BROADCAST_MESG
#define RK_CONF_BROADCAST_MESG (ON)
#endif

/* Builds task-bound endpoints for owned, pool-backed asynchronous messages. */
#ifndef RK_CONF_ASYNCH_MESG
#define RK_CONF_ASYNCH_MESG (ON)
#endif

/* Builds server-bound channels for synchronous send or invocation. */
#ifndef RK_CONF_CHANNEL
#define RK_CONF_CHANNEL (ON)
#endif
#if !defined(RK_CONF_SYNCH_MESG) && defined(RK_CONF_CHANNEL)
#define RK_CONF_SYNCH_MESG RK_CONF_CHANNEL /* compatibility */
#endif


/* Builds the Most-Recent Message publication service. */
#ifndef RK_CONF_MRM
#define RK_CONF_MRM (ON)
#endif

/******************************************************************************/
/********* 4. ERROR HANDLING **************************************************/
/******************************************************************************/

/* Enables public API argument, state, and ownership validation. */
#ifndef NDEBUG
#ifndef RK_CONF_ERR_CHECK
#define RK_CONF_ERR_CHECK (ON)
#endif

/* Enables kernel fault capture and fault-handler dispatch. */
#ifndef RK_CONF_FAULT
#if (RK_CONF_ERR_CHECK == ON)
#define RK_CONF_FAULT (ON)
#endif
#endif

/* Prints captured fault information to stderr. */
#ifndef RK_CONF_FAULT_PRINT_STDERR
#if (RK_CONF_ERR_CHECK == ON)
#define RK_CONF_FAULT_PRINT_STDERR (OFF)
#endif
#endif
#endif /* NDEBUG */

/*************/

/******************************************************************************/
/********* CONFIGURATION CHECKS ***********************************************/
/******************************************************************************/


#if (!RK_CONFIG_BOOL_VALID(RK_CONF_ARMV6M) ||                               \
     !RK_CONFIG_BOOL_VALID(RK_CONF_POSTPROC) ||                             \
     !RK_CONFIG_BOOL_VALID(RK_CONF_WATCHDOG) ||                             \
     !RK_CONFIG_BOOL_VALID(RK_CONF_TRACE) ||                                \
     !RK_CONFIG_BOOL_VALID(RK_CONF_TRACE_FRAME_STDOUT) ||                   \
     !RK_CONFIG_BOOL_VALID(RK_CONF_TRACE_TASK_PRIO_HISTORY) ||              \
     !RK_CONFIG_BOOL_VALID(RK_CONF_DYNAMIC_TASK) ||                         \
     !RK_CONFIG_BOOL_VALID(RK_CONF_DYNAMIC_OBJECTS))
#error "Task and scheduler switches must be ON or OFF"
#endif

/* With no PostProc task, PendSV handles batches of expired waits. */
#if (RK_CONF_POSTPROC == OFF) &&                                           \
    ((RK_CONF_DYNAMIC_TASK == ON) || (RK_CONF_CALLOUT_TIMER == ON) ||       \
     (RK_CONF_SLEEP_QUEUE == ON) || (RK_CONF_BROADCAST_MESG == ON))
#error "Dynamic tasks, callouts, sleep queues and broadcasts require PostProc"
#endif

#if (!RK_CONFIG_BOOL_VALID(RK_CONF_ROUND_UP_MS_TO_TICKS) ||                 \
     !RK_CONFIG_BOOL_VALID(RK_CONF_SLEEP_RELEASE) ||                        \
     !RK_CONFIG_BOOL_VALID(RK_CONF_SLEEP_UNTIL) ||                          \
     !RK_CONFIG_BOOL_VALID(RK_CONF_BUSY_DELAY) ||                           \
     !RK_CONFIG_BOOL_VALID(RK_CONF_CALLOUT_TIMER))
#error "Timing switches must be ON or OFF"
#endif

#if (!RK_CONFIG_BOOL_VALID(RK_CONF_SEMAPHORE) ||                            \
     !RK_CONFIG_BOOL_VALID(RK_CONF_MUTEX) ||                                \
     !RK_CONFIG_BOOL_VALID(RK_CONF_SLEEP_QUEUE) ||                          \
     !RK_CONFIG_BOOL_VALID(RK_CONF_BARRIER) ||                              \
     !RK_CONFIG_BOOL_VALID(RK_CONF_CONDVAR) ||                              \
     !RK_CONFIG_BOOL_VALID(RK_CONF_MAILBOX) ||                              \
     !RK_CONFIG_BOOL_VALID(RK_CONF_BROADCAST_MESG) ||                       \
     !RK_CONFIG_BOOL_VALID(RK_CONF_ASYNCH_MESG) ||                          \
     !RK_CONFIG_BOOL_VALID(RK_CONF_SYNCH_MESG) ||                           \
     !RK_CONFIG_BOOL_VALID(RK_CONF_MRM))
#error "Inter-task communication switches must be ON or OFF"
#endif

#if (!RK_CONFIG_BOOL_VALID(RK_CONF_ERR_CHECK) ||                            \
     !RK_CONFIG_BOOL_VALID(RK_CONF_FAULT) ||                                \
     !RK_CONFIG_BOOL_VALID(RK_CONF_FAULT_PRINT_STDERR))
#error "Error-handling switches must be ON or OFF"
#endif


/******************************************************************************/
/********* QEMU UNIT TEST CONFIGURATION ***************************************/
/******************************************************************************/
#if defined(RK_QEMU_UNIT_TEST)
/* Unit tests compile all exercised services into every test image. */
#undef RK_CONF_DYNAMIC_TASK
#define RK_CONF_DYNAMIC_TASK (ON)
#undef RK_CONF_SLEEP_RELEASE
#define RK_CONF_SLEEP_RELEASE (ON)
#undef RK_CONF_SLEEP_UNTIL
#define RK_CONF_SLEEP_UNTIL (ON)
#undef RK_CONF_BUSY_DELAY
#define RK_CONF_BUSY_DELAY (ON)
#undef RK_CONF_CALLOUT_TIMER
#define RK_CONF_CALLOUT_TIMER (ON)

#undef RK_CONF_SEMAPHORE
#define RK_CONF_SEMAPHORE (ON)
#undef RK_CONF_MUTEX
#define RK_CONF_MUTEX (ON)
#undef RK_CONF_SLEEP_QUEUE
#define RK_CONF_SLEEP_QUEUE (ON)
#undef RK_CONF_CONDVAR
#define RK_CONF_CONDVAR (ON)
#undef RK_CONF_MAILBOX
#define RK_CONF_MAILBOX (ON)
#undef RK_CONF_BROADCAST_MESG
#define RK_CONF_BROADCAST_MESG (ON)
#undef RK_CONF_ASYNCH_MESG
#define RK_CONF_ASYNCH_MESG (ON)
#undef RK_CONF_SYNCH_MESG
#define RK_CONF_SYNCH_MESG (ON)
#undef RK_CONF_MRM
#define RK_CONF_MRM (ON)

#undef RK_CONF_UNIT_TEST_TASKS
#define RK_CONF_UNIT_TEST_TASKS (4)
#undef RK_CONF_N_USRTASKS_MAX
#define RK_CONF_N_USRTASKS_MAX RK_CONF_UNIT_TEST_TASKS
#undef RK_CONF_SYSTICK_DIV
#define RK_CONF_SYSTICK_DIV (1000UL)

#undef RK_CONF_ERR_CHECK
#define RK_CONF_ERR_CHECK (ON)
#endif /* RK_QEMU_UNIT_TEST */

#endif /* RK_CONFIG_H */
