/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V0.95.2  | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/

#ifndef RK_COMMONDEFS_H
#define RK_COMMONDEFS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <kconfig.h>

/* GNU GCC Attributes*/
#ifdef __GNUC__

#ifndef RK_ASM
#define RK_ASM asm
#endif
#define _HANDLE _PTR

#ifndef RK_COMPILER_BARRIER
#   define RK_COMPILER_BARRIER asm volatile("" ::: "memory");
#endif

#ifndef K_ALIGN
#   define K_ALIGN(x) __attribute__((aligned(x)))
#endif

#ifndef K_ASSUME_ALIGNED
#   define K_ASSUME_ALIGNED(ptr, alignment) __builtin_assume_aligned((ptr), (alignment))
#endif

#ifndef RK_FUNC_WEAK
#   define RK_FUNC_WEAK __attribute__((weak))
#endif

#ifndef RK_FORCE_INLINE
#   define RK_FORCE_INLINE __attribute__((always_inline))
#endif

#ifndef RK_SECTION_HEAP
#   define RK_SECTION_HEAP __attribute__((section("_user_heap")))
#endif

#endif /* __GNUC__*/

#ifndef K_ASSUME_ALIGNED
#define K_ASSUME_ALIGNED(ptr, alignment) (ptr)
#endif

/*** PRIMITIVES  ***/


#ifndef __RK_C_PRIMITIVES__
#   define __RK_C_PRIMITIVES__

#if defined(__ARM_ARCH_7EM__) /* Cortex-M4 / M7 */
#   define ARCH_CM_7EM 1
#   define RK_ARMV7M 1
#elif defined(__ARM_ARCH_7M__) /* Cortex-M3       */
#   define ARCH_CM_7M 1
#   define RK_ARMV7M 1
#elif defined(__ARM_ARCH_6M__) /* Cortex-M0/M0+/ */
#   define ARCH_CM_6M 1
#   define RK_ARMV6M 1
#else
#   error "Unsupported Cortex-M architecture—check your -mcpu/-march"
#endif /* __ARM_ARCH__ */

#if (RK_ARMV6M == 1) || (RK_ARMV7M == 1)
#   define __RK_INT__ signed
#   define __RK_UINT__ unsigned
#   define __RK_ULONG__ unsigned long
#   define __RK_LONG__ long
#   define __RK_ULLONG__ unsigned long long
#   define __RK_LLONG__ long long
#   define __RK_USHORT__ unsigned short
#   define __RK_SHORT__ short
#   define __RK_VOID__ void
#   define __RK_CHAR__ char
#   define __RK_FLOAT__ float
#   define __RK_DOUBLE__ double
#   define __RK_UINTPTR__ unsigned long
#   define __RK_SCHAR__ signed char
#   define __RK_BYTE__ unsigned char
#   define __RK_PROCESSOR_DEFINED__

#ifdef __RK_PROCESSOR_DEFINED__


typedef __RK_INT__ INT;
typedef __RK_UINT__ UINT;
typedef __RK_ULONG__ ULONG;
typedef __RK_LONG__ LONG;
typedef __RK_ULLONG__ ULLONG;
typedef __RK_LLONG__ LLONG;
typedef __RK_USHORT__ USHORT;
typedef __RK_SHORT__ SHORT;
typedef __RK_VOID__ VOID;
typedef __RK_CHAR__ CHAR;
typedef __RK_FLOAT__ FLOAT;
typedef __RK_DOUBLE__ DOUBLE;
typedef __RK_UINTPTR__ UINTPTR;



/* by default in ARMv6/7 char is unsigned */
/* but as one can change it via compiler  */
/* we define SCHAR and BYTE */
typedef __RK_SCHAR__ SCHAR;
typedef __RK_BYTE__ BYTE;

#endif /* (RK_ARMV6M == 1) || (RK_ARMV7M == 1) */
#endif /* __RK_C_PRIMITIVES__ */



/*** KERNEL PRIMITIVE TYPE ALIASES ***/

#ifdef __RK_C_PRIMITIVES__
#define __RK_KERNEL_PRIMITIVES__
#define __RK_PRIO__ BYTE
#define __RK_TID__ BYTE
#define __RK_STACK__ UINT
#define __RK_ERR__ INT
#define __RK_BOOL__ UINT
#define __RK_TICK__ ULONG
#define __RK_STICK__ LONG
#define __RK_PRIO__ BYTE
#define __RK_TID__ BYTE
#define __RK_STACK__ UINT
#define __RK_ERR__ INT
#define __RK_TASK_STATUS__ UINT
#define __RK_FAULT__ INT
#define __RK_OBJ_ID__ UINT
#define __RK_OPTION__ UINT
#define __RK_TASK_EVENT__ ULONG
#define __RK_ADDR__ VOID *
#define __RK_MAIL_TYPE_ATTR__ ULONG __attribute__((__may_alias__))

typedef __RK_TID__ RK_TID;
typedef RK_TID RK_PID;
typedef __RK_STACK__ RK_STACK;
typedef __RK_PRIO__ RK_PRIO;
typedef __RK_TICK__ RK_TICK;
typedef __RK_STICK__ RK_STICK;
typedef __RK_ERR__ RK_ERR;
typedef RK_ERR SYS_ERR;
typedef __RK_TASK_STATUS__ RK_TASK_STATUS;
typedef __RK_FAULT__ RK_FAULT;
typedef __RK_OBJ_ID__ RK_OBJ_ID;
typedef __RK_BOOL__ RK_BOOL;
typedef __RK_TASK_EVENT__ RK_TASK_EVENT;
typedef __RK_OPTION__ RK_OPTION;
typedef __RK_ADDR__ RK_ADDR;
typedef  __RK_MAIL_TYPE_ATTR__ RK_MAIL;



#else
#error "RK0 kernel primitive types are not defined"

#endif
#endif
/*** KERNEL OBJECTS TYPEDEFS ***/


typedef struct RK_OBJ_TCB RK_TCB;
typedef struct RK_OBJ_MEM_PARTITION RK_MEM_PARTITION;
typedef struct RK_STRUCT_LIST RK_LIST;
typedef struct RK_STRUCT_LIST_EXT RK_LIST_EXT;
typedef struct RK_STRUCT_LIST_NODE RK_NODE;
typedef RK_LIST RK_TCBQ;
typedef struct RK_STRUCT_RING_BUFFER RK_FIFO;
typedef struct RK_STRUCT_QUERY_INFO RK_QUERY_INFO;

/* Pointer to TCB is a Task Handle */
typedef struct RK_OBJ_TCB *RK_TASK_HANDLE;
typedef struct RK_STRUCT_TIMEOUT_NODE RK_TIMEOUT_NODE;

/*  internal functions */

VOID kSchLock(VOID);
VOID kSchUnlock(VOID);
VOID kPendCtxSwtch(VOID);

#if (RK_CONF_DYNAMIC_TASK == ON)
typedef struct RK_STRUCT_DYNAMIC_TASK_ATTR RK_DYNAMIC_TASK_ATTR;
#endif

#if (RK_CONF_CALLOUT_TIMER == ON)

typedef struct RK_OBJ_TIMER RK_TIMER;
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
typedef RK_TIMER *RK_TIMER_HANDLE;
#endif

#endif

#if (RK_CONF_SLEEP_QUEUE == ON)


#ifndef __RK_CONDVAR_TYPE__
#define __RK_CONDVAR_TYPE__  struct RK_OBJ_SLEEP_QUEUE
#endif

typedef __RK_CONDVAR_TYPE__ RK_SLEEP_QUEUE;
typedef __RK_CONDVAR_TYPE__ RK_CONDVAR;

#if (RK_CONF_DYNAMIC_OBJECTS == ON)
typedef RK_SLEEP_QUEUE *RK_SLEEP_QUEUE_HANDLE;
#endif

#endif

#if (RK_CONF_BARRIER == ON)
typedef struct RK_OBJ_BARRIER RK_BARRIER;
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
typedef RK_BARRIER *RK_BARRIER_HANDLE;
#endif
#endif

#if (RK_CONF_SEMAPHORE == ON)

typedef struct RK_OBJ_SEMAPHORE RK_SEMAPHORE;
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
typedef RK_SEMAPHORE *RK_SEMAPHORE_HANDLE;
#endif
#endif

#if (RK_CONF_MUTEX == ON)

typedef struct RK_OBJ_MUTEX RK_MUTEX;
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
typedef RK_MUTEX *RK_MUTEX_HANDLE;
#endif

#endif


#if (RK_CONF_MAILBOX == ON)
typedef struct RK_OBJ_MAILBOX RK_MAILBOX;
typedef VOID (*RK_MAILBOX_CALLBACK)(RK_MAILBOX *);
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
typedef RK_MAILBOX *RK_MAILBOX_HANDLE;
#endif
#endif

#if (RK_CONF_BROADCAST_MESG == ON)
typedef struct RK_OBJ_BROADCAST_MESG RK_BROADCAST_MESG;
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
typedef RK_BROADCAST_MESG *RK_BROADCAST_MESG_HANDLE;
#endif
#endif


#if (RK_CONF_ASYNCH_MESG == ON)
typedef struct RK_OBJ_MESG RK_MESG;
typedef struct RK_OBJ_MESG_ENDPOINT RK_MESG_ENDPOINT;

#define RK_MESG_SEND_ONLY ((RK_OPTION)0x01U)
#define RK_MESG_SEND_RECV ((RK_OPTION)0x02U)

typedef enum
{
  RK_MESG_STATE_FREE = 0U,
  RK_MESG_STATE_ALLOCATED,
  RK_MESG_STATE_QUEUED,
  RK_MESG_STATE_RECEIVED
} RK_MESG_STATE;
#endif /* RK_CONF_ASYNCH_MESG */

#if (RK_CONF_SYNCH_MESG == ON)
typedef enum
{
  RK_CHANNEL_IDLE = 0U,
  RK_CHANNEL_QUEUED,
  RK_CHANNEL_ACTIVE,
  RK_CHANNEL_ABANDONED,
  RK_CHANNEL_REPLIED /* Reply copied, caller has yet to finish the call. */
} RK_CHANNEL_STATE;

typedef struct RK_OBJ_CHANNEL RK_CHANNEL;
typedef struct RK_STRUCT_CHANNEL_BINDING RK_CHANNEL_BINDING;
typedef struct RK_STRUCT_CHANNEL_CALL_DATA RK_CHANNEL_CALL_DATA;
typedef struct RK_STRUCT_CHANNEL_ATTR RK_CHANNEL_ATTR;

/* Alternatives, not combinable flags. */
#define SYNCH_SEND ((RK_OPTION)0x01U)
#define SYNCH_INVOCATION ((RK_OPTION)0x02U)
#endif

#if (RK_CONF_MRM == ON)

typedef struct RK_OBJ_MRM_BUF RK_MRM_BUF;
typedef struct RK_OBJ_MRM RK_MRM;
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
typedef RK_MRM *RK_MRM_HANDLE;
#endif

#endif

/* Function pointers */
typedef void (*RK_TASKENTRY)(void *);     /* Task entry function pointer */
typedef void (*RK_TIMER_CALLOUT)(void *); /* Callout (timers)             */

/* Values */

#ifndef UINT8_MAX
#define UINT8_MAX (0xFF) /* 255 */
#endif
#ifndef INT8_MAX
#define INT8_MAX (0x7F) /* 127 */
#endif
#ifndef UINT16_MAX
#define UINT16_MAX (0xFFFF)
#endif
#ifndef INT16_MAX
#define INT16_MAX (0x7FFF)
#endif
#ifndef UINT32_MAX
#define UINT32_MAX (0xFFFFFFFF) /* 4,294,976,295 */
#endif
#ifndef INT32_MAX
#define INT32_MAX (0x7FFFFFFF) /* 2,147,483,547 */
#endif

#ifndef RK_PRIO_TYPE_MAX
#define RK_PRIO_TYPE_MAX UINT8_MAX
#endif

#ifndef RK_INT_MAX
#define RK_INT_MAX INT32_MAX
#endif

#ifndef RK_UINT_MAX
#define RK_UINT_MAX UINT32_MAX
#endif

#ifndef RK_ULONG_MAX
#define RK_ULONG_MAX UINT32_MAX
#endif

#ifndef RK_LONG_MAX
#define RK_LONG_MAX INT32_MAX
#endif

#ifndef RK_TICK_TYPE_MAX
#define RK_TICK_TYPE_MAX RK_ULONG_MAX
#endif

/* we do not use std _Bool on kernel objects */


#ifndef RK_FALSE
#define RK_FALSE (RK_BOOL)0U
#endif
#ifndef RK_TRUE
#define RK_TRUE (RK_BOOL)1U
#endif

/* Null pointer */
#ifndef NULL
#define NULL ((void *)(0))
#endif

#ifdef NULL
#ifndef NIL
#define NIL NULL
#endif
#endif

/*** Stackframe Registers offset ***/

#ifndef RK_STACK_OFFSET
#define RK_STACK_OFFSET

#define PSR_OFFSET 1
#define PC_OFFSET 2
#define LR_OFFSET 3
#define R12_OFFSET 4
#define R3_OFFSET 5
#define R2_OFFSET 6
#define R1_OFFSET 7
#define R0_OFFSET 8
#define R11_OFFSET 9
#define R10_OFFSET 10
#define R9_OFFSET 11
#define R8_OFFSET 12
#define R7_OFFSET 13
#define R6_OFFSET 14
#define R5_OFFSET 15
#define R4_OFFSET 16

#endif

/* Stack paint */

#ifndef RK_STACK_GUARD
#define RK_STACK_GUARD (0x0BADC0DEU)
#endif

#ifndef RK_STACK_PATTERN
#define RK_STACK_PATTERN (0xA5A5A5A5U)
#endif

#ifndef RK_MIN_STACKSIZE
#define RK_MIN_STACKSIZE 128U
#endif

/*** For kconfig.h ***/
#ifndef RK_CONF_MIN_PRIO
#define RK_CONF_MIN_PRIO 31
#endif


#ifndef RK_IDLETASK_ID
#define RK_IDLETASK_ID ((RK_TID)(0x00))
#endif

#ifndef RK_POSTPROC_TASK_ID
#define RK_POSTPROC_TASK_ID ((RK_TID)(0x01))
#endif

#define RK_N_SYSTASKS 2U /* Idle and PostProc */

#ifndef RK_POSTPROC_SYSTASK_PRIO
#define RK_POSTPROC_SYSTASK_PRIO (RK_PRIO)0
#endif

#ifndef RK_RDYQSIZ
#define RK_RDYQSIZ 33U
#endif
#ifndef RK_NTHREADS
#define RK_NTHREADS (RK_CONF_N_USRTASKS_MAX + RK_N_SYSTASKS)
#endif

#ifndef RK_CONF_NTASKS
#define RK_CONF_NTASKS RK_NTHREADS
#endif



/*** SERVICE TOKENS  ***/
/* Blocking option */
#define RK_WAIT_FOREVER ((RK_TICK)0xFFFFFFFF)
#define RK_NO_WAIT ((RK_TICK)0x0)

/* PostProcessing  Signals */
#define RK_POSTPROC_SIG ((RK_TASK_EVENT)0x1)
#define RK_POSTPROC_TIMER_SIG ((RK_TASK_EVENT)0x2)
#define RK_POSTPROC_TIMEOUT_SIG ((RK_TASK_EVENT)0x4)

/* OPTIONS */
#define RK_NO_PREEMPT (RK_OPTION)0U
#define RK_PREEMPT (RK_OPTION)1U
#define RK_OPT_TASK_NO_PREEMPT RK_NO_PREEMPT
#define RK_OPT_TASK_PREEMPT RK_PREEMPT

/* Semaphore and sleep-queue waiter selection (fixed at initialisation). */
#define RK_WAIT_FIFO ((RK_OPTION)0U)
#define RK_WAIT_PRIORITY ((RK_OPTION)1U)

#define RK_EVENT_ANY ((RK_OPTION)0x2)
#define RK_EVENT_ALL ((RK_OPTION)0x4)
#define RK_OPT_EVENT_ANY RK_EVENT_ANY
#define RK_OPT_EVENT_ALL RK_EVENT_ALL

/* aliases for backward compatibility */
#define RK_EVENT_FLAGS_ANY RK_EVENT_ANY
#define RK_EVENT_FLAGS_ALL RK_EVENT_ALL
#define RK_FLAGS_ANY RK_EVENT_ANY
#define RK_FLAGS_ALL RK_EVENT_ALL

#define RK_TIMER_RELOAD (RK_OPTION)(1U)
#define RK_TIMER_ONESHOT (RK_OPTION)(0U)
#define RK_OPT_TIMER_RELOAD RK_TIMER_RELOAD
#define RK_OPT_TIMER_ONESHOT RK_TIMER_ONESHOT

/* TIMEOUT CODES */
/* elapsed bounded waiting on a public event object */
#define RK_TIMEOUT_BLOCKING ((UINT)0x1)

/* elapsed bounded waiting on a private event */
#define RK_TIMEOUT_EVENTFLAGS ((UINT)0x2)

/* elapsed waiting on an application timer */
#define RK_TIMEOUT_CALL ((UINT)0x4)

/* elapsed waiting on a sleep/delay/until/release */
#define RK_TIMEOUT_TIME_EVENT ((UINT)0x8)

/* elapsed waiting on direct synchronous message send */
#define RK_TIMEOUT_SYNCH_SEND ((UINT)0x10)

/* elapsed waiting on direct synchronous message receive */
#define RK_TIMEOUT_SYNCH_RECV ((UINT)0x20)

/* elapsed waiting on synchronous message invocation reply */
#define RK_TIMEOUT_SYNCH_CALL ((UINT)0x40)

/*** Task Events ***/

#if (RK_CONF_ASYNCH_MESG == ON)
#ifndef RK_ANY_TASK
#define RK_ANY_TASK ((RK_TASK_HANDLE)(ULONG)0xFFFFFFFFUL)
#endif
#ifndef RK_MESG_PRIO_CEILING_NONE
/* Sentinel value: no asynchronous-message priority ceiling on this pool. */
#define RK_MESG_PRIO_CEILING_NONE ((RK_PRIO)RK_PRIO_TYPE_MAX)
#endif
#endif /* RK_CONF_ASYNCH_MESG */

#if (RK_CONF_BARRIER == ON)
#ifndef RK_BARRIER_PRIO_CEILING_NONE
/* Sentinel value: no barrier priority ceiling. */
#define RK_BARRIER_PRIO_CEILING_NONE ((RK_PRIO)RK_PRIO_TYPE_MAX)
#endif
#endif /* RK_CONF_BARRIER */

#if (RK_CONF_BROADCAST_MESG == ON)
#ifndef RK_BROADCAST_MESG_PRIO_CEILING_NONE
/* Sentinel value: no broadcast mailbox priority ceiling. */
#define RK_BROADCAST_MESG_PRIO_CEILING_NONE ((RK_PRIO)RK_PRIO_TYPE_MAX)
#endif

#ifndef RK_BROADCAST_WAIT_RECV
#define RK_BROADCAST_WAIT_RECV ((UINT)0xB001)
#endif

#ifndef RK_BROADCAST_DELIVER
#define RK_BROADCAST_DELIVER ((UINT)0xB002)
#endif

#ifndef RK_BROADCAST_WAIT_SEND
#define RK_BROADCAST_WAIT_SEND ((UINT)0xB101)
#endif



#endif /* RK_CONF_BROADCAST_MESG */

#define RK_ALL_EVENTS ((RK_TASK_EVENT)0xFFFFFFFF)

#define RK_EVENT_1 ((RK_TASK_EVENT)0x00000001)
#define RK_EVENT_2 ((RK_TASK_EVENT)0x00000002)
#define RK_EVENT_3 ((RK_TASK_EVENT)0x00000004)
#define RK_EVENT_4 ((RK_TASK_EVENT)0x00000008)
#define RK_EVENT_5 ((RK_TASK_EVENT)0x00000010)
#define RK_EVENT_6 ((RK_TASK_EVENT)0x00000020)
#define RK_EVENT_7 ((RK_TASK_EVENT)0x00000040)
#define RK_EVENT_8 ((RK_TASK_EVENT)0x00000080)
#define RK_EVENT_9 ((RK_TASK_EVENT)0x00000100)
#define RK_EVENT_10 ((RK_TASK_EVENT)0x00000200)
#define RK_EVENT_11 ((RK_TASK_EVENT)0x00000400)
#define RK_EVENT_12 ((RK_TASK_EVENT)0x00000800)
#define RK_EVENT_13 ((RK_TASK_EVENT)0x00001000)
#define RK_EVENT_14 ((RK_TASK_EVENT)0x00002000)
#define RK_EVENT_15 ((RK_TASK_EVENT)0x00004000)
#define RK_EVENT_16 ((RK_TASK_EVENT)0x00008000)
#define RK_EVENT_17 ((RK_TASK_EVENT)0x00010000)
#define RK_EVENT_18 ((RK_TASK_EVENT)0x00020000)
#define RK_EVENT_19 ((RK_TASK_EVENT)0x00040000)
#define RK_EVENT_20 ((RK_TASK_EVENT)0x00080000)
#define RK_EVENT_21 ((RK_TASK_EVENT)0x00100000)
#define RK_EVENT_22 ((RK_TASK_EVENT)0x00200000)
#define RK_EVENT_23 ((RK_TASK_EVENT)0x00400000)
#define RK_EVENT_24 ((RK_TASK_EVENT)0x00800000)
#define RK_EVENT_25 ((RK_TASK_EVENT)0x01000000)
#define RK_EVENT_26 ((RK_TASK_EVENT)0x02000000)
#define RK_EVENT_27 ((RK_TASK_EVENT)0x04000000)
#define RK_EVENT_28 ((RK_TASK_EVENT)0x08000000)
#define RK_EVENT_29 ((RK_TASK_EVENT)0x10000000)
#define RK_EVENT_30 ((RK_TASK_EVENT)0x20000000)
#define RK_EVENT_31 ((RK_TASK_EVENT)0x40000000)
#define RK_EVENT_32 ((RK_TASK_EVENT)0x80000000)

/* Mutex locking protocols */
#define RK_NO_PROTOCOL ((RK_OPTION)0U)
#define RK_PRIO_INHERITANCE ((RK_OPTION)1U)
#define RK_PRIO_CEILING ((RK_OPTION)2U)
#define RK_OPT_MUTEX_NO_PROTOCOL RK_NO_PROTOCOL
#define RK_OPT_MUTEX_PRIO_INHERITANCE RK_PRIO_INHERITANCE
#define RK_OPT_MUTEX_PRIO_CEILING RK_PRIO_CEILING
#define RK_NO_CEILING ((RK_PRIO)0xFFU)

/* Kernel object name string */
#define RK_NAME_SIZE (8U)
#define RK_OBJ_MAX_NAME_LEN RK_NAME_SIZE

/* Max period - half-way ULONG*/
#define RK_MAX_PERIOD ((RK_TICK)(~(RK_TICK)0 >> 1))
/* 0x7FFFFFFF */

/* RETURN VALUES */

#define RK_ERR_SUCCESS ((RK_ERR)0x0)
/* Generic error (-1) */
#define RK_ERR_ERROR ((RK_ERR) - 1)

/* Non-service specific retval (100) */
#define RK_ERR_OBJ_NULL ((RK_ERR) - 100)
#define RK_ERR_OBJ_NOT_INIT ((RK_ERR) - 101)
#define RK_ERR_LIST_EMPTY ((RK_ERR)102)
#define RK_ERR_EMPTY_WAITING_QUEUE ((RK_ERR)103)
#define RK_ERR_READY_QUEUE ((RK_ERR) - 104)
#define RK_ERR_INVALID_PRIO ((RK_ERR) - 105)
#define RK_ERR_TASK_INVALID_ST ((RK_ERR) - 108)
#define RK_ERR_INVALID_ISR_PRIMITIVE ((RK_ERR) - 109)
#define RK_ERR_INVALID_PARAM ((RK_ERR) - 110)
#define RK_ERR_INVALID_OBJ ((RK_ERR) - 111)
#define RK_ERR_OBJ_DOUBLE_INIT ((RK_ERR) - 112)
#define RK_ERR_TASK_POOL_NOT_INIT ((RK_ERR) - 113)
#define RK_ERR_TASK_ALREADY_INIT ((RK_ERR)113)
#define RK_ERR_TASK_POOL_EMPTY ((RK_ERR)114)
#define RK_ERR_TASK_NOT_SUSPENDED ((RK_ERR)115)
#define RK_ERR_INVALID_OWNER ((RK_ERR)-116)
/* Memory Pool Service retval (200)*/
#define RK_ERR_MEM_FREE ((RK_ERR) - 200)
#define RK_ERR_MEM_INIT ((RK_ERR) - 201)
#define RK_ERR_MEM_SIZE ((RK_ERR) - 202)
#define RK_ERR_MEM_EMPTY ((RK_ERR)203) /* for object allocation */

/* Synchronisation Services retval (300) */
#define RK_ERR_MUTEX_REC_LOCK ((RK_ERR) - 300)
#define RK_ERR_MUTEX_NOT_OWNER ((RK_ERR) - 301)
#define RK_ERR_MUTEX_LOCKED ((RK_ERR)302)
#define RK_ERR_MUTEX_NOT_LOCKED ((RK_ERR) - 303)
#define RK_ERR_FLAGS_NOT_MET ((RK_ERR)304)
#define RK_ERR_SEMA_BLOCKED ((RK_ERR)305)
#define RK_ERR_SEMA_FULL ((RK_ERR)306)
#define RK_ERR_NOWAIT ((RK_ERR)307)

/* Message Passing Services retval (400) */
#define RK_ERR_INVALID_DEPTH ((RK_ERR) - 400)
#define RK_ERR_INVALID_MSG_SIZE ((RK_ERR) - 401)
#define RK_ERR_BUFFER_FULL ((RK_ERR)402)
#define RK_ERR_BUFFER_EMPTY ((RK_ERR)403)
#define RK_ERR_NOT_OWNER ((RK_ERR) - 404)
#define RK_ERR_HAS_OWNER ((RK_ERR) - 405)
#define RK_ERR_CHANNEL_BUSY ((RK_ERR)407)
#define RK_ERR_SYNCH_CALL_BUSY ((RK_ERR)409)
#define RK_ERR_SYNCH_CALL_NOT_ACTIVE ((RK_ERR) - 410)
#define RK_ERR_MESG_INVALID_STATE ((RK_ERR) - 411)

/* Time-related */
#define RK_ERR_NULL_TIMEOUT_NODE ((RK_ERR) - 500)
#define RK_ERR_INVALID_TIMEOUT ((RK_ERR) - 501)
#define RK_ERR_TIMEOUT ((RK_ERR)502)
#define RK_ERR_ELAPSED_PERIOD ((RK_ERR)503)

/* Faults */

#define RK_GENERIC_FAULT ((RK_FAULT)RK_ERR_ERROR)
#define RK_FAULT_READY_QUEUE ((RK_FAULT)RK_ERR_READY_QUEUE)
#define RK_FAULT_OBJ_NULL ((RK_FAULT)RK_ERR_OBJ_NULL)
#define RK_FAULT_OBJ_NOT_INIT ((RK_FAULT)RK_ERR_OBJ_NOT_INIT)
#define RK_FAULT_OBJ_DOUBLE_INIT ((RK_FAULT)RK_ERR_OBJ_DOUBLE_INIT)
#define RK_FAULT_HAS_OWNER ((RK_FAULT)RK_ERR_HAS_OWNER)
#define RK_FAULT_TASK_INVALID_PRIO ((RK_FAULT)RK_ERR_INVALID_PRIO)
#define RK_FAULT_UNLOCK_OWNED_MUTEX ((RK_FAULT)RK_ERR_MUTEX_NOT_OWNER)
#define RK_FAULT_MUTEX_REC_LOCK ((RK_FAULT)RK_ERR_MUTEX_REC_LOCK)
#define RK_FAULT_MUTEX_NOT_LOCKED ((RK_FAULT)RK_ERR_MUTEX_NOT_LOCKED)
#define RK_FAULT_INVALID_ISR_PRIMITIVE ((RK_FAULT)RK_ERR_INVALID_ISR_PRIMITIVE)

#define RK_FAULT_TASK_INVALID_STATE ((RK_FAULT)RK_ERR_TASK_INVALID_ST)
#define RK_FAULT_INVALID_OBJ ((RK_FAULT)RK_ERR_INVALID_OBJ)
#define RK_FAULT_INVALID_PARAM ((RK_FAULT)RK_ERR_INVALID_PARAM)
#define RK_FAULT_INVALID_TIMEOUT ((RK_FAULT)RK_ERR_INVALID_TIMEOUT)
#define RK_FAULT_MEM_FREE ((RK_FAULT)RK_ERR_MEM_FREE)
#define RK_FAULT_MEM_SIZE ((RK_FAULT)RK_ERR_MEM_SIZE)
#define RK_FAULT_SYNCH_CALL_NOT_ACTIVE ((RK_FAULT)RK_ERR_SYNCH_CALL_NOT_ACTIVE)
#define RK_FAULT_MESG_INVALID_STATE ((RK_FAULT)RK_ERR_MESG_INVALID_STATE)
#define RK_FAULT_TASK_POOL_NOT_INIT ((RK_FAULT)RK_ERR_TASK_POOL_NOT_INIT)
#define RK_FAULT_INVALID_OWNER  ((RK_FAULT)RK_ERR_INVALID_OWNER)
#define RK_FAULT_STACK_OVERFLOW ((RK_FAULT)0xFAFAFAFA)
#define RK_FAULT_TASK_COUNT_MISMATCH ((RK_FAULT)0xFBFBFBFB)
#define RK_FAULT_KERNEL_VERSION ((RK_FAULT)0xFCFCFCFC)
#define RK_FAULT_APP_CRASH ((RK_FAULT)0xFFFFFC7C)                /* -900 */
#define RK_FAULT_INIT_KERNEL ((RK_FAULT)0xFFFFFC72)              /* -910 */
#define RK_FAULT_MISSING_APPLICATION_INIT ((RK_FAULT)0xFFFFFC6C) /* -920 */

/* TASK STATES */

#define RK_INVALID_TASK_STATE ((RK_TASK_STATUS)0x00)

/* after initTcb_ */
#define RK_TCB_INITIALISED ((RK_TASK_STATUS)0x01)

/* Schedulable */
#define RK_READY ((RK_TASK_STATUS)0x10)

/* Took CPU, running */
#define RK_RUNNING ((RK_TASK_STATUS)0x20)

/* Waiting for a pure signal on sleep queue */
#define RK_SLEEPING ((RK_TASK_STATUS)0x40)

/* Sleeping for an event flag on its own event register */
#define RK_SLEEPING_EV_FLAG ((RK_TASK_STATUS)0x41)

/* Blocked on a semaphore/mutex */
#define RK_BLOCKED ((RK_TASK_STATUS)0x42)

/* Sender blocked on a full message buffer */
#define RK_SENDING ((RK_TASK_STATUS)0x43)

/* Receiver blocked on an empty message buffer */
#define RK_RECEIVING ((RK_TASK_STATUS)0x44)

/* Task sleeping for a given amount of delay */
#define RK_SLEEPING_DELAY ((RK_TASK_STATUS)0x45)

/* Task sleeping until time meets period, phase-locked */
#define RK_SLEEPING_RELEASE ((RK_TASK_STATUS)0x46)

/* Task sleeping until time meets period, not phase-locked */
#define RK_SLEEPING_UNTIL ((RK_TASK_STATUS)0x47)

/* A ready task was blocked by moving it from a ready queue to a sleep queue */
#define RK_UNREADY ((RK_TASK_STATUS)0x48)
#define RK_SLEEPQ_BLOCKED RK_UNREADY /* compatibility with uts */

/* Task waiting for an asynchronous message-pool allocation */
#define RK_WAITING_ALLOC ((RK_TASK_STATUS)0x4A)

/* Slot belonged to a task that has been terminated and released */
#define RK_TASK_TERMINATED ((RK_TASK_STATUS)0x4B)

/* Task suspended itself until another task or ISR resumes it */
#define RK_SELF_SUSPENDED ((RK_TASK_STATUS)0x4C)

/* Task awaiting cleanup by the post-processing task. */
#define RK_TASK_TERMINATING ((RK_TASK_STATUS)0x4D)

/***  KERNEL OBJECT IDS ***/

#define RK_INVALID_KOBJ ((RK_OBJ_ID)0x00000000)

#define RK_SEMAPHORE_KOBJ_ID ((RK_OBJ_ID)0xD00FFF01)
#define RK_SLEEPQ_KOBJ_ID ((RK_OBJ_ID)0xD00FFF02)
#define RK_BARRIER_KOBJ_ID ((RK_OBJ_ID)0xD00FFF03)
#define RK_MUTEX_KOBJ_ID ((RK_OBJ_ID)0xD00FFF04)

#define RK_MESG_KOBJ_ID ((RK_OBJ_ID)0xD01FFF04)
#define RK_MRM_KOBJ_ID ((RK_OBJ_ID)0xD01FFF02)
#define RK_CHANNEL_KOBJ_ID ((RK_OBJ_ID)0xD01FFF06)
#define RK_MESG_ENDPOINT_KOBJ_ID ((RK_OBJ_ID)0xD01FFF07)
#define RK_BROADCAST_MESG_KOBJ_ID ((RK_OBJ_ID)0xD01FFF08)
#define RK_MAILBOX_KOBJ_ID ((RK_OBJ_ID)0xD01FFF09)
#define RK_TIMER_KOBJ_ID ((RK_OBJ_ID)0xD02FFF01)

#define RK_MEMALLOC_KOBJ_ID ((RK_OBJ_ID)0xD04FFF01)

#define RK_TASKHANDLE_KOBJ_ID ((RK_OBJ_ID)0xD08FFF01)

/*** Internal return values ***/
#ifndef RK_ERR_RESCHED_PENDING
#define RK_ERR_RESCHED_PENDING ((RK_ERR)900)
#endif
#ifndef RK_ERR_RESCHED_NOT_NEEDED
#define RK_ERR_RESCHED_NOT_NEEDED ((RK_ERR)901)
#endif

/* CONVENIENCE MACROS */

#ifndef RK_TICK_INTERVAL_MS
#define RK_TICK_INTERVAL_MS (1000UL / RK_CONF_SYSTICK_DIV)
#endif

#ifndef RK_TICKS_TO_MS
#define RK_TICKS_TO_MS(ticks) ((ticks) * RK_TICK_INTERVAL_MS)
#endif

#ifndef K_ERR_HANDLER
#define K_ERR_HANDLER(x) kErrHandler(x)
#endif
#ifndef K_BLOCKING_ON_ISR
#define K_BLOCKING_ON_ISR(timeout) ((kIsISR() && (timeout > 0)) ? (1U) : (0))
#endif

#ifndef K_GET_CONTAINER_ADDR
#ifndef offsetof
#define offsetof(TYPE, MEMBER) __builtin_offsetof(TYPE, MEMBER)
#endif
#define K_GET_CONTAINER_ADDR(memberPtr, containerType, memberName)             \
  ((containerType *)((unsigned char *)(memberPtr) -                            \
                     offsetof(containerType, memberName)))
#endif

#define RK_NO_ARGS (NULL)

#define RK_UNUSEARGS (void)(args);

#define K_UNUSE(x) (void)(x)

#ifndef UNUSED
#define UNUSED(x) K_UNUSE(x)

#endif

#ifndef RK_ABORT
#ifdef NDEBUG
#define RK_ABORT (void)(0);
#else
#define RK_ABORT                                                               \
  RK_ASM volatile("CPSID I" : : : "memory");                                   \
  RK_ASM volatile("BKPT #0");                                                  \
  while (1) {                                                                  \
    RK_ASM volatile("NOP");                                                    \
  }
#endif
#endif

#ifdef NDEBUG
#define K_ASSERT(x)                                                            \
  ((void)(x)) /* it must be void(x) so it does not give unused variable        \
             warnings */
#else
#ifdef assert
#define K_ASSERT(x) assert(x)
#else
/* CONFIGURE YOUR ASSERTION(s) MACROS */
#define K_ASSERT(x)                                                            \
  do {                                                                         \
    if ((x) == 0) {                                                            \
      RK_ABORT                                                                 \
    }                                                                          \
  } while (0)
#endif
#endif
#ifndef K_ERR_CHECK
#define K_ERR_CHECK(x)                                                         \
  do {                                                                         \
    K_ASSERT((x) == RK_ERR_SUCCESS);                                           \
  } while (0)
#endif

/* Port word size in bytes, a power of two. */
#ifndef RK_WORD_SIZE
#define RK_WORD_SIZE (sizeof(ULONG))
#endif

/* Test an unsigned byte count or an address converted to UINTPTR. */
#ifndef RK_IS_WORD_ALIGNED
#define RK_IS_WORD_ALIGNED(VALUE)                                              \
  (((VALUE) & ((RK_WORD_SIZE) - 1UL)) == 0UL)
#endif

/* Each element must fit one rounded block. The typedef also works locally. */
#define RK_MEM_POOL_STRIDE_CHECK(POOL)                                        \
    typedef CHAR POOL##StrideCheck[                                           \
        (sizeof((POOL)[0]) >= sizeof(BYTE *) &&                               \
         RK_IS_WORD_ALIGNED(sizeof((POOL)[0]))) ? 1 : -1] __attribute__((unused))

/* get the size of a type in bytes and return in words */
#ifndef RK_TYPE_WORD_COUNT
#define RK_TYPE_WORD_COUNT(TYPE)                                               \
  ((UINT)(((sizeof(TYPE) + RK_WORD_SIZE - 1UL)) / RK_WORD_SIZE))
#endif

/* round a number of words to the next power of 2 up to 16 */
#ifndef RK_ROUND_POW2_1_2_4_8_16
#define RK_ROUND_POW2_1_2_4_8_16(W)                                            \
  (((W) <= 1UL)   ? 1UL                                                        \
   : ((W) <= 2UL) ? 2UL                                                        \
   : ((W) <= 4UL) ? 4UL                                                        \
   : ((W) <= 8UL) ? 8UL                                                        \
                  : 16UL)
#endif

/* get the size of a type in words rounded to the next power of 2 */
#ifndef RK_TYPE_SIZE_POW2_WORDS
#define RK_TYPE_SIZE_POW2_WORDS(TYPE)                                          \
  RK_ROUND_POW2_1_2_4_8_16(RK_TYPE_WORD_COUNT(TYPE))
#endif

/* Timeout node setup for running tasks */
#ifndef RK_TASK_TIMEOUT_WAITINGQUEUE_SETUP
#define RK_TASK_TIMEOUT_WAITINGQUEUE_SETUP                                     \
  RK_gRunPtr->timeoutNode.timeoutType = RK_TIMEOUT_BLOCKING;                   \
  RK_COMPILER_BARRIER
#endif

#ifndef RK_TASK_TIMEOUT_EVENTFLAGS
#define RK_TASK_TIMEOUT_EVENTFLAGS                                             \
  RK_gRunPtr->timeoutNode.timeoutType = RK_TIMEOUT_EVENTFLAGS;                 \
  RK_COMPILER_BARRIER
#endif

#ifndef RK_TASK_SLEEP_TIMEOUT_SETUP
#define RK_TASK_SLEEP_TIMEOUT_SETUP                                            \
  RK_gRunPtr->timeoutNode.timeoutType = RK_TIMEOUT_TIME_EVENT;                 \
  RK_COMPILER_BARRIER
#endif

#ifdef __cplusplus
}
#endif
#endif
