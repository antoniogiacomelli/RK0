/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RK_CONFIG_THREAD_METRIC_H
#define RK_CONFIG_THREAD_METRIC_H

/* Thread-Metric builds one workload per image. The IDs are defined in
 * benchmarks/benchmark_batch.c. Select the services and application tasks
 * for that workload. Idle and PostProc are present in every image. */
#ifndef RK_CONF_TRACE
#define RK_CONF_TRACE (OFF)
#endif
#define RK_CONF_DYNAMIC_TASK (OFF)
#define RK_CONF_DYNAMIC_OBJECTS (OFF)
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
#define RK_CONF_ASYNCH_MESG (OFF)
#define RK_CONF_BROADCAST_MESG (OFF)
#define RK_CONF_CHANNEL (OFF)
#define RK_CONF_MRM (OFF)
#define RK_CONF_ERR_CHECK (OFF)
#define RK_CONF_FAULT (OFF)
#define RK_CONF_FAULT_PRINT_STDERR (OFF)

/* Interrupt processing (4) and synchronization (7) use semaphores. */
#define RK_CONF_SEMAPHORE ((RK_THREAD_METRIC_BENCH == 4) || (RK_THREAD_METRIC_BENCH == 7))
/* Message processing (6) uses a single-slot mailbox. */
#define RK_CONF_MAILBOX (RK_THREAD_METRIC_BENCH == 6)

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

#endif /* RK_CONFIG_THREAD_METRIC_H */
