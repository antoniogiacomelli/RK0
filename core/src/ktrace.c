/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V0.93.3  | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* COMPONENT: KERNEL TRACE CONSOLE                                            */
/******************************************************************************/

#define RK_SOURCE_CODE

#include <kapi.h>
#include <ktrace.h>
#include <stdarg.h>
#include <stdio.h>

#if (RK_CONF_TRACE == ON)

#define RK_TRACE_RX_EVENT RK_EVENT_32
#define RK_TRACE_OVERFLOW_EVENT RK_EVENT_31

#if ((RK_CONF_TRACE_FRAME_STDOUT == ON) ||                                  \
     (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U))
#define RK_TRACE_FRAME_MAX_LEN 64U
#define RK_TRACE_FRAME_MAGIC_0 ((BYTE)'R')
#define RK_TRACE_FRAME_MAGIC_1 ((BYTE)'K')
#define RK_TRACE_FRAME_MAGIC_2 ((BYTE)'T')
#define RK_TRACE_FRAME_MAGIC_3 ((BYTE)'R')
#define RK_TRACE_FRAME_VERSION 1U
#endif

#if ((RK_CONF_SYNCH_MESG == ON) || (RK_CONF_ASYNCH_MESG == ON))
#define RK_TRACE_HAS_IPC (ON)
#else
#define RK_TRACE_HAS_IPC (OFF)
#endif

#if ((RK_CONF_BROADCAST_MESG == ON) || (RK_CONF_MESG_QUEUE == ON) || \
     (RK_TRACE_HAS_IPC == ON))
#define RK_TRACE_HAS_MESG_OBJECTS (ON)
#else
#define RK_TRACE_HAS_MESG_OBJECTS (OFF)
#endif

typedef struct
{
    VOID *objPtr;
    RK_OBJ_ID objID;
    UINT recordHead;
    UINT recordCount;
    RK_TRACE_RECORD_INFO records[RK_CONF_TRACE_RECORD_DEPTH];
} RK_TRACE_OBJECT_SLOT;

typedef struct
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
} RK_TRACE_NAMED_OBJECT;

typedef struct
{
    RK_BOOL valid;
    RK_TID tid;
    CHAR taskName[RK_NAME_SIZE];
    RK_TASK_STATUS status;
    CHAR const *ipcNamePtr;
    CHAR serverName[RK_NAME_SIZE];
    RK_BOOL serverValid;
    RK_PRIO serverPriority;
    RK_PRIO serverNominal;
    CHAR peerName[RK_NAME_SIZE];
    RK_BOOL peerValid;
    RK_PRIO taskPriority;
    RK_PRIO taskNominal;
    CHAR const *stateNamePtr;
    ULONG bytes;
    ULONG callWaiters;
    ULONG acceptWaiters;
    ULONG sendWaiters;
    UINT active;
} RK_TRACE_IPC_ROW;

static RK_TRACE_OBJECT_SLOT traceObjects[RK_CONF_TRACE_MAX_OBJECTS];
static ULONG tracePrioChanges[RK_NTHREADS];
#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
static RK_TRACE_PRIO_RECORD_INFO
    tracePrioRecords[RK_NTHREADS][RK_CONF_TRACE_RECORD_DEPTH];
static UINT tracePrioRecordHead[RK_NTHREADS];
static UINT tracePrioRecordCount[RK_NTHREADS];
#endif
static UINT traceObjectCount;
static RK_TICK traceTaskTicks[RK_NTHREADS];
static ULONG traceTaskCycles[RK_NTHREADS];
static RK_TICK traceWindowTicks;
static RK_TASK_HANDLE traceTaskHandle;
static RK_STACK traceStack[RK_CONF_TRACE_STACKSIZE] K_ALIGN(8);
static CHAR traceLine[RK_CONF_TRACE_LINE_LEN];
static UINT traceLineLen;
static RK_BOOL traceLineFramed;
static RK_BOOL traceReplyFramed;
static CHAR traceReply[256];
#if (RK_CONF_TRACE_OVERFLOW_BACKLOG > 0U)
static RK_TRACE_OVERFLOW_INFO
    traceOverflowBacklog[RK_CONF_TRACE_OVERFLOW_BACKLOG];
static UINT traceOverflowHead;
static UINT traceOverflowTail;
static UINT traceOverflowCount;
static ULONG traceOverflowDropped;
static ULONG traceOverflowSequence;
#endif
#if (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U)
static BYTE
    traceFrameBuffer[RK_CONF_TRACE_FRAME_BUFFER_DEPTH][RK_TRACE_FRAME_MAX_LEN];
static BYTE traceFrameLen[RK_CONF_TRACE_FRAME_BUFFER_DEPTH];
static UINT traceFrameHead;
static UINT traceFrameCount;
static ULONG traceFrameDropped;
#endif

static VOID kTraceTask_(VOID *args);
#if (RK_TRACE_HAS_MESG_OBJECTS == ON)
static RK_BOOL kTraceMesgInfoFromSlot_(
    RK_TRACE_OBJECT_SLOT const *const slotPtr,
    RK_TRACE_OBJECT_INFO *const outPtr);
#endif
#if ((RK_CONF_SEMAPHORE == ON) || (RK_CONF_MUTEX == ON))
static RK_BOOL kTraceSyncInfoFromSlot_(
    RK_TRACE_OBJECT_SLOT const *const slotPtr,
    RK_TRACE_SYNC_INFO *const outPtr);
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
static RK_BOOL kTraceTimerInfoFromSlot_(
    RK_TRACE_OBJECT_SLOT const *const slotPtr,
    RK_TRACE_TIMER_INFO *const outPtr);
#endif
static RK_TRACE_OBJECT_SLOT *kTraceFindSlot_(VOID const *const objPtr);
static CHAR const *kTraceActorName_(RK_TID const tid);
static CHAR const *kTraceSlotObjName_(RK_TRACE_OBJECT_SLOT const *const slotPtr);
static RK_BOOL kTraceRecordSlot_(RK_TRACE_OBJECT_SLOT *const slotPtr,
                                 RK_TRACE_OP const op,
                                 RK_ERR const result, ULONG const value);
static RK_BOOL kTraceOverflowEnqueueObject_(
    RK_TRACE_OBJECT_SLOT const *const slotPtr,
    RK_TRACE_RECORD_INFO const *const recordPtr);
#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
static RK_BOOL kTraceOverflowEnqueueTaskPrio_(
    RK_TCB const *const taskPtr,
    RK_TRACE_PRIO_RECORD_INFO const *const recordPtr);
#endif
static RK_BOOL kTraceOverflowEnqueueTaskOverrun_(
    RK_TCB const *const taskPtr,
    RK_TRACE_OVERRUN_RECORD_INFO const *const recordPtr);
static VOID kTraceOverflowSignal_(VOID);
static VOID kTraceOverflowDrain_(VOID);
#if ((RK_CONF_TRACE_FRAME_STDOUT == ON) ||                                  \
     (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U))
static RK_BOOL kTraceOverflowFrameBuild_(
    RK_TRACE_OVERFLOW_INFO const *const infoPtr, BYTE *const framePtr,
    UINT *const lenPtr);
#if (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U)
static VOID kTraceFrameBufferStore_(BYTE const *const framePtr,
                                    UINT const len);
static VOID kTraceFrameBufferPrint_(RK_BOOL const clear);
#endif
#endif

INT RK_FUNC_WEAK kTraceUartGetc(CHAR *const chPtr)
{
    K_UNUSE(chPtr);
    return (0);
}

VOID RK_FUNC_WEAK kTraceUartRxEnable(VOID)
{
}

VOID RK_FUNC_WEAK kTraceUartWriteReply(CHAR const *bufPtr, UINT len)
{
    (void)fwrite(bufPtr, 1U, len, stdout);
    (void)fflush(stdout);
}

static VOID kTracePrintf_(CHAR const *format, ...) __attribute__((format(printf, 1, 2)));

/* Print to standard output or format a bounded reply for the framed trace
 * output hook. */
static VOID kTracePrintf_(CHAR const *format, ...)
{
    va_list args;
    va_start(args, format);
    if (traceReplyFramed == RK_TRUE)
    {
        int const len = vsnprintf(traceReply, sizeof(traceReply), format, args);
        if ((len > 0) && ((UINT)len < sizeof(traceReply)))
            kTraceUartWriteReply(traceReply, (UINT)len);
        else if (len != 0)
        {
            static const CHAR error[] = "\r\nktrace: reply formatting failed\r\n";
            kTraceUartWriteReply(error, sizeof(error) - 1U);
        }
    }
    else
    {
        (void)vprintf(format, args);
    }
    va_end(args);
}

VOID kTraceInputSignalFromISR(VOID)
{
    if (traceTaskHandle != NULL)
    {
        kEventSet(traceTaskHandle, RK_TRACE_RX_EVENT);
    }
}

/* Copy a name into the fixed-size trace field and ensure it is terminated. */
static VOID kTraceNameCopy_(CHAR *const dstPtr, CHAR const *srcPtr)
{
    UINT i = 0U;

    if (dstPtr == NULL)
    {
        return;
    }

    if (srcPtr == NULL)
    {
        srcPtr = "";
    }

    for (; i < (RK_NAME_SIZE - 1U); i++)
    {
        dstPtr[i] = srcPtr[i];
        if (srcPtr[i] == '\0')
        {
            return;
        }
    }
    dstPtr[i] = '\0';
}

#if (RK_CONF_MRM == ON)
/* Copy a name while reserving room for a suffix and the terminating null. */
static VOID kTraceNameWithSuffix_(CHAR *const dstPtr, CHAR const *srcPtr,
                                  CHAR const suffix)
{
    UINT i = 0U;

    if ((dstPtr == NULL) || (srcPtr == NULL))
    {
        return;
    }

    for (; (i < (RK_NAME_SIZE - 2U)) && (srcPtr[i] != '\0'); i++)
    {
        dstPtr[i] = srcPtr[i];
    }

    dstPtr[i] = suffix;
    dstPtr[i + 1U] = '\0';
}
#endif

#if ((RK_TRACE_HAS_MESG_OBJECTS == ON) || (RK_CONF_SEMAPHORE == ON) || \
     (RK_CONF_MUTEX == ON))
/* Copy the owner's task name or use the console placeholder for an unowned
 * object. */
static VOID kTraceOwnerNameCopy_(CHAR *const dstPtr,
                                 RK_TCB const *const ownerPtr)
{
    if (ownerPtr == NULL)
    {
        kTraceNameCopy_(dstPtr, "-");
        return;
    }
    kTraceNameCopy_(dstPtr, ownerPtr->taskName);
}
#endif

/* Locate the writable name field for a supported kernel object type. */
static CHAR *kTraceObjNameBuf_(VOID *const objPtr, RK_OBJ_ID const objID)
{
    if (objPtr == NULL)
    {
        return (NULL);
    }

    switch (objID)
    {
        case RK_MEMALLOC_KOBJ_ID:
            return (((RK_MEM_PARTITION *)objPtr)->objName);
#if (RK_CONF_SEMAPHORE == ON)
        case RK_SEMAPHORE_KOBJ_ID:
            return (((RK_SEMAPHORE *)objPtr)->objName);
#endif
#if (RK_CONF_SLEEP_QUEUE == ON)
        case RK_SLEEPQ_KOBJ_ID:
            return (((RK_SLEEP_QUEUE *)objPtr)->objName);
#endif
#if (RK_CONF_BARRIER == ON)
        case RK_BARRIER_KOBJ_ID:
            return (((RK_BARRIER *)objPtr)->objName);
#endif
#if (RK_CONF_MUTEX == ON)
        case RK_MUTEX_KOBJ_ID:
            return (((RK_MUTEX *)objPtr)->objName);
#endif
#if (RK_CONF_MESG_QUEUE == ON)
        case RK_MESGQQUEUE_KOBJ_ID:
            return (((RK_MESG_QUEUE *)objPtr)->objName);
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
        case RK_BROADCAST_MESG_KOBJ_ID:
            return (((RK_BROADCAST_MESG *)objPtr)->objName);
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
        case RK_MESG_ENDPOINT_KOBJ_ID:
            return (((RK_MESG_ENDPOINT *)objPtr)->objName);
#endif
#if (RK_CONF_SYNCH_MESG == ON)
        case RK_CHANNEL_KOBJ_ID:
            return (((RK_CHANNEL *)objPtr)->objName);
#endif
#if (RK_CONF_MRM == ON)
        case RK_MRM_KOBJ_ID:
            return (((RK_MRM *)objPtr)->objName);
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
        case RK_TIMER_KOBJ_ID:
            return (((RK_TIMER *)objPtr)->objName);
#endif
        default:
            return (NULL);
    }
}

/* Read the object identifier shared by the supported kernel object layouts. */
static RK_OBJ_ID kTraceObjectId_(VOID const *const objPtr)
{
    if (objPtr == NULL)
    {
        return (RK_INVALID_KOBJ);
    }

    return (((RK_TRACE_NAMED_OBJECT const *)objPtr)->objID);
}

/* Map a task status to its short console label. */
static const CHAR *kTraceStatusName_(RK_TASK_STATUS const status)
{
    switch (status)
    {
        case RK_TCB_INITIALISED:
            return ("INIT");
        case RK_READY:
            return ("RDY");
        case RK_RUNNING:
            return ("RUN");
        case RK_SLEEPING:
            return ("SLEEP");
        case RK_SLEEPING_EV_FLAG:
            return ("EVFLAG");
        case RK_BLOCKED:
            return ("BLKD");
        case RK_SENDING:
            return ("SEND");
        case RK_RECEIVING:
            return ("RECV");
        case RK_SLEEPING_DELAY:
            return ("SLPDLY");
        case RK_SLEEPING_RELEASE:
            return ("SLPREL");
        case RK_SLEEPING_UNTIL:
            return ("SLPUNTIL");
        case RK_UNREADY:
            return ("SLPQBLK");
        case RK_TASK_TERMINATING:
            return ("TERMPEND");
        case RK_WAITING_ALLOC:
            return ("ALLOC");
        case RK_SELF_SUSPENDED:
            return ("SELFSUSP");
        case RK_TASK_TERMINATED:
            return ("TERM");
        default:
            return ("?");
    }
}

/* Map an event wait mode to its console label. */
static const CHAR *kTraceEventOptName_(RK_OPTION const opt)
{
    switch (opt)
    {
        case RK_OPT_EVENT_ANY:
            return ("ANY");
        case RK_OPT_EVENT_ALL:
            return ("ALL");
        default:
            return ("-");
    }
}

/* Map a kernel object identifier to its short type label. */
static const CHAR *kTraceObjName_(RK_OBJ_ID const objID)
{
    switch (objID)
    {
        case RK_MEMALLOC_KOBJ_ID:
            return ("mem");
#if (RK_CONF_SLEEP_QUEUE == ON)
        case RK_SLEEPQ_KOBJ_ID:
            return ("sleepq");
#endif
#if (RK_CONF_BARRIER == ON)
        case RK_BARRIER_KOBJ_ID:
            return ("barrier");
#endif
#if (RK_CONF_MRM == ON)
        case RK_MRM_KOBJ_ID:
            return ("mrm");
#endif
#if (RK_CONF_MESG_QUEUE == ON)
        case RK_MESGQQUEUE_KOBJ_ID:
            return ("mesgq");
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
        case RK_BROADCAST_MESG_KOBJ_ID:
            return ("bcast");
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
        case RK_MESG_ENDPOINT_KOBJ_ID:
            return ("amesg");
#endif
#if (RK_CONF_SYNCH_MESG == ON)
        case RK_CHANNEL_KOBJ_ID:
            return ("channel");
#endif
#if (RK_CONF_SEMAPHORE == ON)
        case RK_SEMAPHORE_KOBJ_ID:
            return ("sema");
#endif
#if (RK_CONF_MUTEX == ON)
        case RK_MUTEX_KOBJ_ID:
            return ("mutex");
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
        case RK_TIMER_KOBJ_ID:
            return ("timer");
#endif
        default:
            return ("?");
    }
}

/* Map a recorded trace operation to its console mnemonic. */
static const CHAR *kTraceOpName_(RK_TRACE_OP const op)
{
    switch (op)
    {
        case RK_TRACE_OP_INIT:
            return ("init");
        case RK_TRACE_OP_NAME:
            return ("name");
        case RK_TRACE_OP_QUERY:
            return ("query");
        case RK_TRACE_OP_ALLOC:
            return ("alloc");
        case RK_TRACE_OP_FREE:
            return ("free");
        case RK_TRACE_OP_SEND:
            return ("send");
        case RK_TRACE_OP_RECV:
            return ("recv");
        case RK_TRACE_OP_JAM:
            return ("jam");
        case RK_TRACE_OP_POST:
            return ("post");
        case RK_TRACE_OP_PEND:
            return ("pend");
        case RK_TRACE_OP_BLOCK:
            return ("block");
        case RK_TRACE_OP_SEND_BLOCK:
            return ("sendblk");
        case RK_TRACE_OP_RECV_BLOCK:
            return ("recvblk");
        case RK_TRACE_OP_JAM_BLOCK:
            return ("jamblk");
        case RK_TRACE_OP_PEND_BLOCK:
            return ("pendblk");
        case RK_TRACE_OP_LOCK_BLOCK:
            return ("lockblk");
        case RK_TRACE_OP_WAIT:
            return ("wait");
        case RK_TRACE_OP_WAIT_BLOCK:
            return ("waitblk");
        case RK_TRACE_OP_WAKE:
            return ("wake");
        case RK_TRACE_OP_TIMEOUT:
            return ("timeout");
        case RK_TRACE_OP_RESET:
            return ("reset");
        case RK_TRACE_OP_LOCK:
            return ("lock");
        case RK_TRACE_OP_UNLOCK:
            return ("unlock");
        case RK_TRACE_OP_CALL:
            return ("call");
        case RK_TRACE_OP_ACCEPT:
            return ("accept");
        case RK_TRACE_OP_DONE:
            return ("done");
        case RK_TRACE_OP_RESERVE:
            return ("reserve");
        case RK_TRACE_OP_PUBLISH:
            return ("publish");
        case RK_TRACE_OP_GET:
            return ("get");
        case RK_TRACE_OP_UNGET:
            return ("unget");
        case RK_TRACE_OP_CANCEL:
            return ("cancel");
        case RK_TRACE_OP_RELOAD:
            return ("reload");
        case RK_TRACE_OP_EXPIRE:
            return ("expire");
        case RK_TRACE_OP_OVERRUN:
            return ("overrun");
        case RK_TRACE_OP_PEEK:
            return ("peek");
        case RK_TRACE_OP_OVERWRITE:
            return ("overwrite");
        case RK_TRACE_OP_POST_BLOCK:
            return ("postblk");
        case RK_TRACE_OP_PEEK_BLOCK:
            return ("peekblk");
        default:
            return ("?");
    }
}

/* Scan past the stack guard and paint pattern to find the first word
 * touched by the task. */
static RK_STACK kTraceStackFirstUsedIndex_(RK_TCB const *const taskPtr)
{
    if ((taskPtr == NULL) || (taskPtr->stackBufPtr == NULL))
    {
        return (0U);
    }

    for (RK_STACK i = 1U; i < taskPtr->stackSize; i++)
    {
        if (taskPtr->stackBufPtr[i] != RK_STACK_PATTERN)
        {
            return (i);
        }
    }
    return (taskPtr->stackSize);
}

/* Convert the first used stack index to a free-word count, excluding the
 * guard. */
static RK_STACK kTraceStackFreeFromIndex_(RK_STACK const firstUsedIndex)
{
    if (firstUsedIndex == 0U)
    {
        return (0U);
    }
    return (firstUsedIndex - 1U);
}

/* Return the address of a stack word if the index is within the task's
 * stack. */
static VOID const *kTraceStackWordPtr_(
    RK_TCB const *const taskPtr,
    RK_STACK const wordIndex)
{
    if ((taskPtr == NULL) || (taskPtr->stackBufPtr == NULL) ||
        (wordIndex >= taskPtr->stackSize))
    {
        return (NULL);
    }
    return ((VOID const *)&taskPtr->stackBufPtr[wordIndex]);
}

/* Return the address of the last word in a task's stack. */
static VOID const *kTraceStackLastPtr_(RK_TCB const *const taskPtr)
{
    if ((taskPtr == NULL) || (taskPtr->stackSize == 0U))
    {
        return (NULL);
    }
    return (kTraceStackWordPtr_(taskPtr, taskPtr->stackSize - 1U));
}

/* Find the registered trace slot for an object by address. */
static RK_TRACE_OBJECT_SLOT *kTraceFindSlot_(VOID const *const objPtr)
{
    if (objPtr == NULL)
    {
        return (NULL);
    }

    for (UINT i = 0U; i < traceObjectCount; i++)
    {
        if (traceObjects[i].objPtr == objPtr)
        {
            return (&traceObjects[i]);
        }
    }
    return (NULL);
}

/* Append an object event to its history ring and report whether an
 * overwritten record was queued for persistence. */
static RK_BOOL kTraceRecordSlot_(RK_TRACE_OBJECT_SLOT *const slotPtr,
                                 RK_TRACE_OP const op,
                                 RK_ERR const result, ULONG const value)
{
    RK_TRACE_RECORD_INFO *recordPtr = NULL;
    RK_BOOL overflowQueued = RK_FALSE;

    if ((slotPtr == NULL) || (RK_CONF_TRACE_RECORD_DEPTH == 0U))
    {
        return (RK_FALSE);
    }

    recordPtr = &slotPtr->records[slotPtr->recordHead];
    if (slotPtr->recordCount == RK_CONF_TRACE_RECORD_DEPTH)
    {
        overflowQueued = kTraceOverflowEnqueueObject_(slotPtr, recordPtr);
    }

    recordPtr->tick = RK_gRunTime.globalTick;
    recordPtr->actorPid = (RK_gRunPtr != NULL) ? RK_gRunPtr->tid : UINT8_MAX;
    if (recordPtr->actorPid < RK_NTHREADS)
    {
        recordPtr->actorCycle = traceTaskCycles[recordPtr->actorPid];
        traceTaskCycles[recordPtr->actorPid]++;
    }
    else
    {
        recordPtr->actorCycle = 0UL;
    }
    recordPtr->value = value;
    recordPtr->result = (SHORT)result;
    recordPtr->op = (BYTE)op;

    slotPtr->recordHead =
        (slotPtr->recordHead + 1U) % RK_CONF_TRACE_RECORD_DEPTH;
    if (slotPtr->recordCount < RK_CONF_TRACE_RECORD_DEPTH)
    {
        slotPtr->recordCount++;
    }
    return (overflowQueued);
}

#if (RK_CONF_CALLOUT_TIMER == ON)
/* Sum the callout's delta and those of its predecessors to get the
 * remaining ticks. */
static RK_TICK kTraceTimerRemaining_(RK_TIMER const *const timerPtr)
{
    RK_TICK remaining = 0UL;
    RK_TIMEOUT_NODE const *nodePtr = NULL;

    if (timerPtr == NULL)
    {
        return (0UL);
    }

    nodePtr = &timerPtr->timeoutNode;
    while (nodePtr != NULL)
    {
        remaining += nodePtr->dtick;
        if (nodePtr->prevPtr == NULL)
        {
            break;
        }
        nodePtr = nodePtr->prevPtr;
    }
    return (remaining);
}
#endif

VOID kTraceTick(VOID)
{
    RK_TCB const *runPtr = RK_gRunPtr;
    if ((runPtr != NULL) && (runPtr->tid < RK_NTHREADS))
    {
        traceTaskTicks[runPtr->tid]++;
        traceWindowTicks++;
    }
}

VOID kTraceRegisterObject(VOID *const objPtr, RK_OBJ_ID const objID)
{
    CHAR *objNamePtr = NULL;
    RK_TRACE_OBJECT_SLOT *slotPtr = NULL;
    RK_BOOL overflowQueued = RK_FALSE;

    if ((objPtr == NULL) || (objID == RK_INVALID_KOBJ))
    {
        return;
    }

    RK_CR_AREA
    RK_CR_ENTER
    for (UINT i = 0U; i < traceObjectCount; i++)
    {
        if (traceObjects[i].objPtr == objPtr)
        {
            traceObjects[i].objID = objID;
            RK_CR_EXIT
            return;
        }
    }

    if (traceObjectCount < RK_CONF_TRACE_MAX_OBJECTS)
    {
        slotPtr = &traceObjects[traceObjectCount];
        slotPtr->objPtr = objPtr;
        slotPtr->objID = objID;
        slotPtr->recordHead = 0U;
        slotPtr->recordCount = 0U;
        traceObjectCount++;
    }
    else
    {
        RK_CR_EXIT
        return;
    }

    objNamePtr = kTraceObjNameBuf_(objPtr, objID);
    if ((objNamePtr != NULL) && (objNamePtr[0] == '\0'))
    {
        kTraceNameCopy_(objNamePtr, kTraceObjName_(objID));
    }
    overflowQueued =
        kTraceRecordSlot_(slotPtr, RK_TRACE_OP_INIT, RK_ERR_SUCCESS, 0UL);
    RK_CR_EXIT
    if (overflowQueued == RK_TRUE)
    {
        kTraceOverflowSignal_();
    }
}

VOID kTraceUnregisterObject(VOID *const objPtr)
{
    if (objPtr == NULL)
    {
        return;
    }

    RK_CR_AREA
    RK_CR_ENTER
    for (UINT i = 0U; i < traceObjectCount; i++)
    {
        if (traceObjects[i].objPtr == objPtr)
        {
            UINT const last = traceObjectCount - 1U;
            if (i != last)
            {
                traceObjects[i] = traceObjects[last];
            }
            traceObjects[last].objPtr = NULL;
            traceObjects[last].objID = RK_INVALID_KOBJ;
            traceObjects[last].recordHead = 0U;
            traceObjects[last].recordCount = 0U;
            traceObjectCount--;
            break;
        }
    }
    RK_CR_EXIT
}

RK_ERR kTraceObjectNameSet(VOID *const objPtr, CHAR const *const namePtr)
{
    RK_OBJ_ID objID = RK_INVALID_KOBJ;
    CHAR *objNamePtr = NULL;
    RK_BOOL overflowQueued = RK_FALSE;

    if ((objPtr == NULL) || (namePtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    RK_CR_AREA
    RK_CR_ENTER
    objID = kTraceObjectId_(objPtr);
    objNamePtr = kTraceObjNameBuf_(objPtr, objID);
    if (objNamePtr == NULL)
    {
        RK_CR_EXIT
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        return (RK_ERR_INVALID_OBJ);
    }
    kTraceNameCopy_(objNamePtr, namePtr);
    overflowQueued =
        kTraceRecordSlot_(kTraceFindSlot_(objPtr), RK_TRACE_OP_NAME,
                          RK_ERR_SUCCESS, 0UL);
#if (RK_CONF_MRM == ON)
    if (objID == RK_MRM_KOBJ_ID)
    {
        RK_MRM *const mrmPtr = (RK_MRM *)objPtr;
        kTraceNameWithSuffix_(mrmPtr->mrmMem.objName, namePtr, 'B');
        overflowQueued |=
            kTraceRecordSlot_(kTraceFindSlot_(&mrmPtr->mrmMem),
                              RK_TRACE_OP_NAME, RK_ERR_SUCCESS, 0UL);
        kTraceNameWithSuffix_(mrmPtr->mrmDataMem.objName, namePtr, 'D');
        overflowQueued |=
            kTraceRecordSlot_(kTraceFindSlot_(&mrmPtr->mrmDataMem),
                              RK_TRACE_OP_NAME, RK_ERR_SUCCESS, 0UL);
    }
#endif
    RK_CR_EXIT
    if (overflowQueued == RK_TRUE)
    {
        kTraceOverflowSignal_();
    }
    return (RK_ERR_SUCCESS);
}

VOID kTraceRecordObject(VOID *const objPtr, RK_TRACE_OP const op,
                        RK_ERR const result, ULONG const value)
{
    RK_TRACE_OBJECT_SLOT *slotPtr = NULL;
    RK_BOOL overflowQueued = RK_FALSE;

    if (objPtr == NULL)
    {
        return;
    }

    RK_CR_AREA
    RK_CR_ENTER
    slotPtr = kTraceFindSlot_(objPtr);
    overflowQueued = kTraceRecordSlot_(slotPtr, op, result, value);
    RK_CR_EXIT
    if (overflowQueued == RK_TRUE)
    {
        kTraceOverflowSignal_();
    }
}

VOID kTraceRecordTaskPrio(RK_TASK_HANDLE const taskHandle,
                          RK_PRIO const oldPriority,
                          RK_PRIO const newPriority)
{
    kTraceRecordTaskPrioFrom(taskHandle, oldPriority, newPriority, RK_gRunPtr);
}

VOID kTraceRecordTaskPrioFrom(RK_TASK_HANDLE const taskHandle,
                              RK_PRIO const oldPriority,
                              RK_PRIO const newPriority,
                              RK_TASK_HANDLE const actorHandle)
{
#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
    RK_BOOL overflowQueued = RK_FALSE;
#else
    K_UNUSE(actorHandle);
#endif

    if ((taskHandle == NULL) || (taskHandle->tid >= RK_NTHREADS) ||
        (taskHandle->init != RK_TRUE) || (oldPriority == newPriority))
    {
        return;
    }

    RK_CR_AREA
    RK_CR_ENTER
    RK_TID const tid = taskHandle->tid;
    tracePrioChanges[tid]++;
#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
    RK_TRACE_PRIO_RECORD_INFO *const recordPtr =
        &tracePrioRecords[tid][tracePrioRecordHead[tid]];

    if (tracePrioRecordCount[tid] == RK_CONF_TRACE_RECORD_DEPTH)
    {
        overflowQueued = kTraceOverflowEnqueueTaskPrio_(taskHandle, recordPtr);
    }

    recordPtr->tick = RK_gRunTime.globalTick;
    recordPtr->actorPid =
        (actorHandle != NULL) ? actorHandle->tid : UINT8_MAX;
    if (recordPtr->actorPid < RK_NTHREADS)
    {
        recordPtr->actorCycle = traceTaskCycles[recordPtr->actorPid];
        traceTaskCycles[recordPtr->actorPid]++;
    }
    else
    {
        recordPtr->actorCycle = 0UL;
    }
    recordPtr->oldPriority = oldPriority;
    recordPtr->newPriority = newPriority;
    recordPtr->nominalPriority = taskHandle->prioNominal;
    tracePrioRecordHead[tid] =
        (tracePrioRecordHead[tid] + 1U) % RK_CONF_TRACE_RECORD_DEPTH;
    if (tracePrioRecordCount[tid] < RK_CONF_TRACE_RECORD_DEPTH)
    {
        tracePrioRecordCount[tid]++;
    }
#endif
    RK_CR_EXIT
#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
    if (overflowQueued == RK_TRUE)
    {
        kTraceOverflowSignal_();
    }
#endif
}

VOID kTraceRecordTaskOverrun(RK_TRACE_OVERRUN_KIND const kind,
                             RK_TICK const period, RK_TICK const lateBy,
                             ULONG const skipped)
{
    RK_TRACE_OVERRUN_RECORD_INFO record;
    RK_BOOL queued = RK_FALSE;

    if ((RK_gRunPtr == NULL) || (RK_gRunPtr->tid >= RK_NTHREADS))
    {
        return;
    }

    RK_CR_AREA
    RK_CR_ENTER
    RK_TID const tid = RK_gRunPtr->tid;
    record.tick = RK_gRunTime.globalTick;
    record.actorCycle = traceTaskCycles[tid];
    traceTaskCycles[tid]++;
    record.actorPid = tid;
    record.overrunKind = kind;
    record.period = period;
    record.lateBy = lateBy;
    record.skipped = skipped;
#if ((RK_CONF_SLEEP_RELEASE == ON) || (RK_CONF_SLEEP_UNTIL == ON))
    record.total = RK_gRunPtr->overrunCount;
#else
    record.total = 0UL;
#endif
    queued = kTraceOverflowEnqueueTaskOverrun_(RK_gRunPtr, &record);
    RK_CR_EXIT

    if (queued == RK_TRUE)
    {
        kTraceOverflowSignal_();
    }
}

UINT kTraceTaskSnapshot(RK_TRACE_TASK_INFO *const infoPtr, UINT const maxInfo)
{
    UINT count = 0U;

    if ((infoPtr == NULL) || (maxInfo == 0U))
    {
        return (0U);
    }

    RK_CR_AREA
    RK_CR_ENTER
    for (UINT i = 0U; (i < RK_NTHREADS) && (count < maxInfo); i++)
    {
        RK_TCB const *taskPtr = &RK_gTcbs[i];
        if (taskPtr->init != RK_TRUE)
        {
            continue;
        }

        RK_TRACE_TASK_INFO *outPtr = &infoPtr[count];
        outPtr->taskHandle = (RK_TASK_HANDLE)taskPtr;
        outPtr->tid = taskPtr->tid;
        for (UINT n = 0U; n < RK_OBJ_MAX_NAME_LEN; n++)
        {
            outPtr->name[n] = taskPtr->taskName[n];
        }
        outPtr->status = taskPtr->status;
        outPtr->priority = taskPtr->priority;
        outPtr->prioNominal = taskPtr->prioNominal;
        outPtr->runCnt = taskPtr->runCnt;
        outPtr->lostSignals = taskPtr->lostSignals;
        outPtr->prioChanges = tracePrioChanges[i];
#if ((RK_CONF_SLEEP_RELEASE == ON) || (RK_CONF_SLEEP_UNTIL == ON))
        outPtr->overrunCount = taskPtr->overrunCount;
#else
        outPtr->overrunCount = 0UL;
#endif
#if (RK_CONF_MUTEX == ON)
        outPtr->ownedMutexes = taskPtr->ownedMutexList.size;
#else
        outPtr->ownedMutexes = 0UL;
#endif
        outPtr->eventCurr = taskPtr->flagsCurr;
        outPtr->eventReq = 0UL;
        outPtr->eventOpt = 0U;
        if (taskPtr->status == RK_SLEEPING_EV_FLAG)
        {
            outPtr->eventReq = taskPtr->flagsReq;
            outPtr->eventOpt = taskPtr->flagsOpt;
        }
        outPtr->cpuTicks = traceTaskTicks[i];
        outPtr->cpuPct = 0U;
        if (traceWindowTicks > 0UL)
        {
            outPtr->cpuPct =
                (UINT)((traceTaskTicks[i] * 100UL) / traceWindowTicks);
        }
        RK_STACK const firstUsedIndex = kTraceStackFirstUsedIndex_(taskPtr);
        outPtr->stackFreeWords = kTraceStackFreeFromIndex_(firstUsedIndex);
        outPtr->stackSizeWords = taskPtr->stackSize;
        outPtr->stackFirstPtr = kTraceStackWordPtr_(taskPtr, 0U);
        outPtr->stackLastPtr = kTraceStackLastPtr_(taskPtr);
        outPtr->stackLowWaterPtr = kTraceStackWordPtr_(taskPtr, firstUsedIndex);
        count++;
    }
    RK_CR_EXIT
    return (count);
}

UINT kTraceMesgSnapshot(RK_TRACE_OBJECT_INFO *const infoPtr,
                        UINT const maxInfo)
{
#if (RK_TRACE_HAS_MESG_OBJECTS == ON)
    UINT count = 0U;

    if ((infoPtr == NULL) || (maxInfo == 0U))
    {
        return (0U);
    }

    RK_CR_AREA
    RK_CR_ENTER
    for (UINT i = 0U; (i < traceObjectCount) && (count < maxInfo); i++)
    {
        if (kTraceMesgInfoFromSlot_(&traceObjects[i], &infoPtr[count]) ==
            RK_TRUE)
        {
            count++;
        }
    }
    RK_CR_EXIT
    return (count);
#else
    K_UNUSE(infoPtr);
    K_UNUSE(maxInfo);
    return (0U);
#endif
}

UINT kTraceSemaSnapshot(RK_TRACE_SYNC_INFO *const infoPtr, UINT const maxInfo)
{
#if ((RK_CONF_SEMAPHORE == ON) || (RK_CONF_MUTEX == ON))
    UINT count = 0U;

    if ((infoPtr == NULL) || (maxInfo == 0U))
    {
        return (0U);
    }

    RK_CR_AREA
    RK_CR_ENTER
    for (UINT i = 0U; (i < traceObjectCount) && (count < maxInfo); i++)
    {
        if (kTraceSyncInfoFromSlot_(&traceObjects[i], &infoPtr[count]) ==
            RK_TRUE)
        {
            count++;
        }
    }
    RK_CR_EXIT
    return (count);
#else
    K_UNUSE(infoPtr);
    K_UNUSE(maxInfo);
    return (0U);
#endif
}

UINT kTraceTimerSnapshot(RK_TRACE_TIMER_INFO *const infoPtr,
                         UINT const maxInfo)
{
#if (RK_CONF_CALLOUT_TIMER == ON)
    UINT count = 0U;

    if ((infoPtr == NULL) || (maxInfo == 0U))
    {
        return (0U);
    }

    RK_CR_AREA
    RK_CR_ENTER
    for (UINT i = 0U; (i < traceObjectCount) && (count < maxInfo); i++)
    {
        if (kTraceTimerInfoFromSlot_(&traceObjects[i], &infoPtr[count]) ==
            RK_TRUE)
        {
            count++;
        }
    }
    RK_CR_EXIT
    return (count);
#else
    K_UNUSE(infoPtr);
    K_UNUSE(maxInfo);
    return (0U);
#endif
}

UINT kTraceRecordSnapshot(VOID *const objPtr,
                          RK_TRACE_RECORD_INFO *const infoPtr,
                          UINT const maxInfo)
{
    UINT count = 0U;
    RK_TRACE_OBJECT_SLOT const *slotPtr = NULL;

    if ((objPtr == NULL) || (infoPtr == NULL) || (maxInfo == 0U))
    {
        return (0U);
    }

    RK_CR_AREA
    RK_CR_ENTER
    slotPtr = kTraceFindSlot_(objPtr);
    if (slotPtr != NULL)
    {
        UINT const toCopy =
            (slotPtr->recordCount < maxInfo) ? slotPtr->recordCount : maxInfo;
        UINT start = 0U;
        if (slotPtr->recordCount == RK_CONF_TRACE_RECORD_DEPTH)
        {
            start = slotPtr->recordHead;
        }

        for (UINT i = 0U; i < toCopy; i++)
        {
            UINT const idx = (start + i) % RK_CONF_TRACE_RECORD_DEPTH;
            infoPtr[i] = slotPtr->records[idx];
        }
        count = toCopy;
    }
    RK_CR_EXIT
    return (count);
}

UINT kTraceTaskPrioSnapshot(RK_TASK_HANDLE const taskHandle,
                            RK_TRACE_PRIO_RECORD_INFO *const infoPtr,
                            UINT const maxInfo)
{
#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
    UINT count = 0U;

    if ((taskHandle == NULL) || (infoPtr == NULL) || (maxInfo == 0U) ||
        (taskHandle->tid >= RK_NTHREADS) || (taskHandle->init != RK_TRUE))
    {
        return (0U);
    }

    RK_CR_AREA
    RK_CR_ENTER
    RK_TID const tid = taskHandle->tid;
    UINT const toCopy =
        (tracePrioRecordCount[tid] < maxInfo) ? tracePrioRecordCount[tid] :
                                                maxInfo;
    UINT start = 0U;
    if (tracePrioRecordCount[tid] == RK_CONF_TRACE_RECORD_DEPTH)
    {
        start = tracePrioRecordHead[tid];
    }

    for (UINT i = 0U; i < toCopy; i++)
    {
        UINT const idx = (start + i) % RK_CONF_TRACE_RECORD_DEPTH;
        infoPtr[i] = tracePrioRecords[tid][idx];
    }
    count = toCopy;
    RK_CR_EXIT
    return (count);
#else
    K_UNUSE(taskHandle);
    K_UNUSE(infoPtr);
    K_UNUSE(maxInfo);
    return (0U);
#endif
}

/* Test whether two null-terminated console strings match exactly. */
static RK_BOOL kTraceStrEq_(CHAR const *aPtr, CHAR const *bPtr)
{
    while ((*aPtr != '\0') && (*bPtr != '\0') && (*aPtr == *bPtr))
    {
        aPtr++;
        bPtr++;
    }
    return ((*aPtr == '\0') && (*bPtr == '\0')) ? RK_TRUE : RK_FALSE;
}

/* Check whether a console string begins with the requested command prefix. */
static RK_BOOL kTraceStrStarts_(CHAR const *strPtr, CHAR const *prefixPtr)
{
    while (*prefixPtr != '\0')
    {
        if (*strPtr != *prefixPtr)
        {
            return (RK_FALSE);
        }
        strPtr++;
        prefixPtr++;
    }
    return (RK_TRUE);
}

/* Skip leading spaces while preserving a null input. */
static CHAR const *kTraceSkipSpaces_(CHAR const *strPtr)
{
    while ((strPtr != NULL) && (*strPtr == ' '))
    {
        strPtr++;
    }
    return (strPtr);
}

#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
/* Parse a decimal task identifier and reject values outside the task table. */
static RK_BOOL kTraceParsePid_(CHAR const *strPtr, RK_TID *const tidPtr)
{
    UINT value = 0U;

    if ((strPtr == NULL) || (strPtr[0] == '\0') || (tidPtr == NULL))
    {
        return (RK_FALSE);
    }

    while (*strPtr != '\0')
    {
        if ((*strPtr < '0') || (*strPtr > '9'))
        {
            return (RK_FALSE);
        }
        value = (value * 10U) + (UINT)(*strPtr - '0');
        if (value >= RK_NTHREADS)
        {
            return (RK_FALSE);
        }
        strPtr++;
    }

    *tidPtr = (RK_TID)value;
    return (RK_TRUE);
}

/* Find an initialised task by decimal identifier or exact name. */
static RK_TCB const *kTraceFindTaskByNameOrPid_(CHAR const *const namePtr)
{
    RK_TID tid = 0U;

    if ((namePtr == NULL) || (namePtr[0] == '\0'))
    {
        K_UNUSE(tid);
        return (NULL);
    }

    if (kTraceParsePid_(namePtr, &tid) == RK_TRUE)
    {
        if ((tid < RK_NTHREADS) && (RK_gTcbs[tid].init == RK_TRUE))
        {
            return (&RK_gTcbs[tid]);
        }

        K_UNUSE(tid);
        return (NULL);
    }

    K_UNUSE(tid);

    for (UINT i = 0U; i < RK_NTHREADS; i++)
    {
        if ((RK_gTcbs[i].init == RK_TRUE) &&
            (kTraceStrEq_(RK_gTcbs[i].taskName, namePtr) == RK_TRUE))
        {
            return (&RK_gTcbs[i]);
        }
    }

    return (NULL);
}
#endif

/* Resolve a trace actor's PID to a task name or the console placeholder. */
static CHAR const *kTraceActorName_(RK_TID const tid)
{
    if ((tid < RK_NTHREADS) && (RK_gTcbs[tid].init == RK_TRUE))
    {
        return (RK_gTcbs[tid].taskName);
    }
    return ("-");
}

/* Choose an object's registered name, falling back to its type label. */
static CHAR const *kTraceSlotObjName_(RK_TRACE_OBJECT_SLOT const *const slotPtr)
{
    CHAR *namePtr = NULL;

    if (slotPtr == NULL)
    {
        return ("?");
    }

    namePtr = kTraceObjNameBuf_(slotPtr->objPtr, slotPtr->objID);
    if ((namePtr == NULL) || (namePtr[0] == '\0'))
    {
        return (kTraceObjName_(slotPtr->objID));
    }
    return (namePtr);
}

/* Queue an evicted record for persistence and attach its sequence number
 * and accumulated drop count. */
static RK_BOOL kTraceOverflowEnqueue_(
    RK_TRACE_OVERFLOW_INFO const *const infoPtr)
{
#if (RK_CONF_TRACE_OVERFLOW_BACKLOG > 0U)
    RK_TRACE_OVERFLOW_INFO *outPtr = NULL;

    if (infoPtr == NULL)
    {
        return (RK_FALSE);
    }

    if (traceOverflowCount >= RK_CONF_TRACE_OVERFLOW_BACKLOG)
    {
        traceOverflowDropped++;
        return (RK_FALSE);
    }

    outPtr = &traceOverflowBacklog[traceOverflowHead];
    *outPtr = *infoPtr;
    outPtr->sequence = traceOverflowSequence;
    traceOverflowSequence++;
    outPtr->dropped = traceOverflowDropped;
    traceOverflowDropped = 0UL;
    traceOverflowHead =
        (traceOverflowHead + 1U) % RK_CONF_TRACE_OVERFLOW_BACKLOG;
    traceOverflowCount++;
    return (RK_TRUE);
#else
    K_UNUSE(infoPtr);
    return (RK_FALSE);
#endif
}

/* Copy an evicted object event and its identity fields into the overflow
 * backlog. */
static RK_BOOL kTraceOverflowEnqueueObject_(
    RK_TRACE_OBJECT_SLOT const *const slotPtr,
    RK_TRACE_RECORD_INFO const *const recordPtr)
{
    RK_TRACE_OVERFLOW_INFO info;

    if ((slotPtr == NULL) || (recordPtr == NULL))
    {
        return (RK_FALSE);
    }

    info.kind = RK_TRACE_OVERFLOW_OBJECT;
    info.sequence = 0UL;
    info.objID = slotPtr->objID;
    info.tid = UINT8_MAX;
    kTraceNameCopy_(info.name, kTraceSlotObjName_(slotPtr));
    info.subjectPtr = slotPtr->objPtr;
    info.dropped = 0UL;
    info.objectRecord = *recordPtr;
    info.prioRecord.tick = 0UL;
    info.prioRecord.actorCycle = 0UL;
    info.prioRecord.actorPid = UINT8_MAX;
    info.prioRecord.oldPriority = 0U;
    info.prioRecord.newPriority = 0U;
    info.prioRecord.nominalPriority = 0U;
    info.overrunRecord.tick = 0UL;
    info.overrunRecord.actorCycle = 0UL;
    info.overrunRecord.actorPid = UINT8_MAX;
    info.overrunRecord.overrunKind = RK_TRACE_OVERRUN_RELEASE;
    info.overrunRecord.period = 0UL;
    info.overrunRecord.lateBy = 0UL;
    info.overrunRecord.skipped = 0UL;
    info.overrunRecord.total = 0UL;

    return (kTraceOverflowEnqueue_(&info));
}

#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
/* Copy an evicted task priority record and its task identity into the
 * overflow backlog. */
static RK_BOOL kTraceOverflowEnqueueTaskPrio_(
    RK_TCB const *const taskPtr,
    RK_TRACE_PRIO_RECORD_INFO const *const recordPtr)
{
    RK_TRACE_OVERFLOW_INFO info;

    if ((taskPtr == NULL) || (recordPtr == NULL))
    {
        return (RK_FALSE);
    }

    info.kind = RK_TRACE_OVERFLOW_TASK_PRIO;
    info.sequence = 0UL;
    info.objID = RK_INVALID_KOBJ;
    info.tid = taskPtr->tid;
    kTraceNameCopy_(info.name, taskPtr->taskName);
    info.subjectPtr = taskPtr;
    info.dropped = 0UL;
    info.objectRecord.tick = 0UL;
    info.objectRecord.actorCycle = 0UL;
    info.objectRecord.value = 0UL;
    info.objectRecord.result = 0;
    info.objectRecord.op = 0U;
    info.objectRecord.actorPid = UINT8_MAX;
    info.prioRecord = *recordPtr;
    info.overrunRecord.tick = 0UL;
    info.overrunRecord.actorCycle = 0UL;
    info.overrunRecord.actorPid = UINT8_MAX;
    info.overrunRecord.overrunKind = RK_TRACE_OVERRUN_RELEASE;
    info.overrunRecord.period = 0UL;
    info.overrunRecord.lateBy = 0UL;
    info.overrunRecord.skipped = 0UL;
    info.overrunRecord.total = 0UL;

    return (kTraceOverflowEnqueue_(&info));
}
#endif

/* Copy an evicted task overrun record and its task identity into the
 * overflow backlog. */
static RK_BOOL kTraceOverflowEnqueueTaskOverrun_(
    RK_TCB const *const taskPtr,
    RK_TRACE_OVERRUN_RECORD_INFO const *const recordPtr)
{
    RK_TRACE_OVERFLOW_INFO info;

    if ((taskPtr == NULL) || (recordPtr == NULL))
    {
        return (RK_FALSE);
    }

    info.kind = RK_TRACE_OVERFLOW_TASK_OVERRUN;
    info.sequence = 0UL;
    info.objID = RK_INVALID_KOBJ;
    info.tid = taskPtr->tid;
    kTraceNameCopy_(info.name, taskPtr->taskName);
    info.subjectPtr = taskPtr;
    info.dropped = 0UL;
    info.objectRecord.tick = 0UL;
    info.objectRecord.actorCycle = 0UL;
    info.objectRecord.value = 0UL;
    info.objectRecord.result = 0;
    info.objectRecord.op = 0U;
    info.objectRecord.actorPid = UINT8_MAX;
    info.prioRecord.tick = 0UL;
    info.prioRecord.actorCycle = 0UL;
    info.prioRecord.actorPid = UINT8_MAX;
    info.prioRecord.oldPriority = 0U;
    info.prioRecord.newPriority = 0U;
    info.prioRecord.nominalPriority = 0U;
    info.overrunRecord = *recordPtr;

    return (kTraceOverflowEnqueue_(&info));
}

/* Wake the trace task to drain newly queued overflow records. */
static VOID kTraceOverflowSignal_(VOID)
{
    if (traceTaskHandle != NULL)
    {
        kEventSet(traceTaskHandle, RK_TRACE_OVERFLOW_EVENT);
    }
}

/* Remove the oldest overflow record while protecting the backlog shared
 * with producers. */
static RK_BOOL kTraceOverflowDequeue_(RK_TRACE_OVERFLOW_INFO *const infoPtr)
{
#if (RK_CONF_TRACE_OVERFLOW_BACKLOG > 0U)
    if (infoPtr == NULL)
    {
        return (RK_FALSE);
    }

    RK_CR_AREA
    RK_CR_ENTER
    if (traceOverflowCount == 0U)
    {
        RK_CR_EXIT
        return (RK_FALSE);
    }

    *infoPtr = traceOverflowBacklog[traceOverflowTail];
    traceOverflowTail =
        (traceOverflowTail + 1U) % RK_CONF_TRACE_OVERFLOW_BACKLOG;
    traceOverflowCount--;
    RK_CR_EXIT
    return (RK_TRUE);
#else
    K_UNUSE(infoPtr);
    return (RK_FALSE);
#endif
}

/* Persist queued overflow records from task context. */
static VOID kTraceOverflowDrain_(VOID)
{
    RK_TRACE_OVERFLOW_INFO info;

    while (kTraceOverflowDequeue_(&info) == RK_TRUE)
    {
        kTraceOverflowPersist(&info);
    }
}

#if ((RK_CONF_TRACE_FRAME_STDOUT == ON) ||                                  \
     (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U))
/* Append a byte to the trace frame and return the next offset. */
static UINT kTraceFramePutU8_(BYTE *const bufPtr, UINT const offset,
                              BYTE const value)
{
    bufPtr[offset] = value;
    return (offset + 1U);
}

/* Append a 16-bit value in little-endian order and return the next offset. */
static UINT kTraceFramePutU16_(BYTE *const bufPtr, UINT const offset,
                               UINT const value)
{
    bufPtr[offset] = (BYTE)(value & 0xFFU);
    bufPtr[offset + 1U] = (BYTE)((value >> 8U) & 0xFFU);
    return (offset + 2U);
}

/* Append a 32-bit value in little-endian order and return the next offset. */
static UINT kTraceFramePutU32_(BYTE *const bufPtr, UINT const offset,
                               ULONG const value)
{
    bufPtr[offset] = (BYTE)(value & 0xFFUL);
    bufPtr[offset + 1U] = (BYTE)((value >> 8U) & 0xFFUL);
    bufPtr[offset + 2U] = (BYTE)((value >> 16U) & 0xFFUL);
    bufPtr[offset + 3U] = (BYTE)((value >> 24U) & 0xFFUL);
    return (offset + 4U);
}

/* Append the fixed-width name field to a trace frame. */
static UINT kTraceFramePutName_(BYTE *const bufPtr, UINT offset,
                                CHAR const *const namePtr)
{
    for (UINT i = 0U; i < RK_NAME_SIZE; i++)
    {
        offset = kTraceFramePutU8_(bufPtr, offset, (BYTE)namePtr[i]);
    }
    return (offset);
}

/* Resolve the actor's PID and append its name field to the frame. */
static UINT kTraceFramePutActorName_(BYTE *const bufPtr, UINT const offset,
                                     RK_TID const tid)
{
    return (kTraceFramePutName_(bufPtr, offset, kTraceActorName_(tid)));
}

/* Calculate the frame's 16-bit additive checksum. */
static UINT kTraceFrameChecksum_(BYTE const *const bufPtr, UINT const len)
{
    UINT sum = 0U;

    for (UINT i = 0U; i < len; i++)
    {
        sum = (sum + (UINT)bufPtr[i]) & 0xFFFFU;
    }
    return (sum);
}

/* Print an encoded frame as a hexadecimal console record. */
static VOID kTraceFrameLinePrint_(BYTE const *const bufPtr, UINT const len)
{
    kTracePrintf_("\r\nKTRACE_FRAME ");
    for (UINT i = 0U; i < len; i++)
    {
        kTracePrintf_("%02x", (unsigned int)bufPtr[i]);
    }
    kTracePrintf_("\r\n");
}

/* Encode an overflow record with the frame header, type-specific payload,
 * length, and checksum. */
static RK_BOOL kTraceOverflowFrameBuild_(
    RK_TRACE_OVERFLOW_INFO const *const infoPtr, BYTE *const framePtr,
    UINT *const lenPtr)
{
    UINT offset = 0U;
    UINT checksum = 0U;

    if ((infoPtr == NULL) || (framePtr == NULL) || (lenPtr == NULL))
    {
        return (RK_FALSE);
    }

    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_MAGIC_0);
    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_MAGIC_1);
    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_MAGIC_2);
    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_MAGIC_3);
    offset = kTraceFramePutU8_(framePtr, offset, RK_TRACE_FRAME_VERSION);
    offset = kTraceFramePutU8_(framePtr, offset, (BYTE)infoPtr->kind);
    offset = kTraceFramePutU16_(framePtr, offset, 0U);
    offset = kTraceFramePutU32_(framePtr, offset, infoPtr->sequence);
    offset = kTraceFramePutU32_(framePtr, offset, infoPtr->dropped);
    offset =
        kTraceFramePutU32_(framePtr, offset, (ULONG)infoPtr->subjectPtr);
    offset = kTraceFramePutName_(framePtr, offset, infoPtr->name);

    if (infoPtr->kind == RK_TRACE_OVERFLOW_OBJECT)
    {
        RK_TRACE_RECORD_INFO const *const recordPtr = &infoPtr->objectRecord;
        offset = kTraceFramePutU32_(framePtr, offset, infoPtr->objID);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->tick);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->actorCycle);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->value);
        offset =
            kTraceFramePutU16_(framePtr, offset, (UINT)recordPtr->result);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->op);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->actorPid);
        offset =
            kTraceFramePutActorName_(framePtr, offset, recordPtr->actorPid);
    }
    else if (infoPtr->kind == RK_TRACE_OVERFLOW_TASK_PRIO)
    {
        RK_TRACE_PRIO_RECORD_INFO const *const recordPtr =
            &infoPtr->prioRecord;
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->tick);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->actorCycle);
        offset = kTraceFramePutU8_(framePtr, offset, infoPtr->tid);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->actorPid);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->oldPriority);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->newPriority);
        offset =
            kTraceFramePutU8_(framePtr, offset, recordPtr->nominalPriority);
        offset =
            kTraceFramePutActorName_(framePtr, offset, recordPtr->actorPid);
    }
    else if (infoPtr->kind == RK_TRACE_OVERFLOW_TASK_OVERRUN)
    {
        RK_TRACE_OVERRUN_RECORD_INFO const *const recordPtr =
            &infoPtr->overrunRecord;
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->tick);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->actorCycle);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->actorPid);
        offset = kTraceFramePutU8_(framePtr, offset, recordPtr->overrunKind);
        offset =
            kTraceFramePutActorName_(framePtr, offset, recordPtr->actorPid);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->period);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->lateBy);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->skipped);
        offset = kTraceFramePutU32_(framePtr, offset, recordPtr->total);
    }
    else
    {
        return (RK_FALSE);
    }

    kTraceFramePutU16_(framePtr, 6U, offset + 2U);
    checksum = kTraceFrameChecksum_(framePtr, offset);
    offset = kTraceFramePutU16_(framePtr, offset, checksum);
    *lenPtr = offset;
    return (RK_TRUE);
}

#if (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U)
/* Keep a frame in the capture ring and count any overwritten frame. */
static VOID kTraceFrameBufferStore_(BYTE const *const framePtr, UINT const len)
{
    if ((framePtr == NULL) || (len == 0U) || (len > RK_TRACE_FRAME_MAX_LEN))
    {
        return;
    }

    if (traceFrameCount == RK_CONF_TRACE_FRAME_BUFFER_DEPTH)
    {
        traceFrameDropped++;
    }
    else
    {
        traceFrameCount++;
    }

    for (UINT i = 0U; i < len; i++)
    {
        traceFrameBuffer[traceFrameHead][i] = framePtr[i];
    }
    traceFrameLen[traceFrameHead] = (BYTE)len;
    traceFrameHead =
        (traceFrameHead + 1U) % RK_CONF_TRACE_FRAME_BUFFER_DEPTH;
}

/* Print captured frames in order and optionally reset the capture ring. */
static VOID kTraceFrameBufferPrint_(RK_BOOL const clear)
{
    UINT start = 0U;
    UINT count = traceFrameCount;

    if (count == RK_CONF_TRACE_FRAME_BUFFER_DEPTH)
    {
        start = traceFrameHead;
    }

    kTracePrintf_("\r\nKTRACE_DUMP frames=%u dropped=%lu\r\n",
           count, traceFrameDropped);
    for (UINT i = 0U; i < count; i++)
    {
        UINT const idx = (start + i) % RK_CONF_TRACE_FRAME_BUFFER_DEPTH;
        kTraceFrameLinePrint_(traceFrameBuffer[idx], traceFrameLen[idx]);
    }

    if (clear == RK_TRUE)
    {
        traceFrameHead = 0U;
        traceFrameCount = 0U;
        traceFrameDropped = 0UL;
    }
}
#endif
#endif

VOID RK_FUNC_WEAK kTraceOverflowPersist(
    RK_TRACE_OVERFLOW_INFO const *const infoPtr)
{
    if (infoPtr == NULL)
    {
        return;
    }

#if ((RK_CONF_TRACE_FRAME_STDOUT == ON) ||                                  \
     (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U))
    BYTE frame[RK_TRACE_FRAME_MAX_LEN];
    UINT len = 0U;

    if (kTraceOverflowFrameBuild_(infoPtr, frame, &len) == RK_FALSE)
    {
        return;
    }
#if (RK_CONF_TRACE_FRAME_STDOUT == ON)
    kTraceFrameLinePrint_(frame, len);
#elif (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U)
    kTraceFrameBufferStore_(frame, len);
#endif
#else
    K_UNUSE(infoPtr);
#endif
}

/* Find the registered object whose display name matches the requested
 * selector. */
static RK_TRACE_OBJECT_SLOT *kTraceFindSlotByName_(CHAR const *const namePtr)
{
    if ((namePtr == NULL) || (namePtr[0] == '\0'))
    {
        return (NULL);
    }

    for (UINT i = 0U; i < traceObjectCount; i++)
    {
        if (kTraceStrEq_(kTraceSlotObjName_(&traceObjects[i]), namePtr) ==
            RK_TRUE)
        {
            return (&traceObjects[i]);
        }
    }
    return (NULL);
}

#if (RK_TRACE_HAS_MESG_OBJECTS == ON)
/* Snapshot the owner, buffer usage, and waiter counts for a registered
 * message object. */
static RK_BOOL kTraceMesgInfoFromSlot_(
    RK_TRACE_OBJECT_SLOT const *const slotPtr,
    RK_TRACE_OBJECT_INFO *const outPtr)
{
    if ((slotPtr == NULL) || (outPtr == NULL))
    {
        return (RK_FALSE);
    }

#if (RK_CONF_BROADCAST_MESG == ON)
    if (slotPtr->objID == RK_BROADCAST_MESG_KOBJ_ID)
    {
        RK_BROADCAST_MESG const *objPtr = slotPtr->objPtr;
        if ((objPtr == NULL) || (objPtr->init != RK_TRUE))
            return (RK_FALSE);
        outPtr->objID = slotPtr->objID;
        kTraceNameCopy_(outPtr->objName, objPtr->objName);
        outPtr->objPtr = objPtr;
        kTraceOwnerNameCopy_(outPtr->ownerName, NULL);
        outPtr->ownerPtr = NULL;
        outPtr->buffered = (objPtr->activeReceivers != 0UL) ? 1UL : 0UL;
        outPtr->capacity = 1UL;
        outPtr->waitingSenders = objPtr->waitingSenders.size;
        outPtr->waitingReceivers = objPtr->waitingReceivers.size;
        outPtr->waitingRequesters = 0UL;
        outPtr->active = (objPtr->activeReceivers != 0UL) ? 1U : 0U;
        return (RK_TRUE);
    }
#endif
#if (RK_CONF_MESG_QUEUE == ON)
    if (slotPtr->objID == RK_MESGQQUEUE_KOBJ_ID)
    {
        RK_MESG_QUEUE const *objPtr = (RK_MESG_QUEUE const *)slotPtr->objPtr;
        if ((objPtr == NULL) || (objPtr->init != RK_TRUE))
        {
            return (RK_FALSE);
        }
        outPtr->objID = slotPtr->objID;
        kTraceNameCopy_(outPtr->objName, objPtr->objName);
        outPtr->objPtr = objPtr;
        kTraceOwnerNameCopy_(outPtr->ownerName, NULL);
        outPtr->ownerPtr = NULL;
        outPtr->buffered = objPtr->ringBuf.nFull;
        outPtr->capacity = objPtr->ringBuf.maxBuf;
        outPtr->waitingSenders = objPtr->waitingSenders.size;
        outPtr->waitingReceivers = objPtr->waitingReceivers.size;
        outPtr->waitingRequesters = 0UL;
        outPtr->active = 0U;
        return (RK_TRUE);
    }
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
    if (slotPtr->objID == RK_MESG_ENDPOINT_KOBJ_ID)
    {
        RK_MESG_ENDPOINT const *const objPtr =
            (RK_MESG_ENDPOINT const *)slotPtr->objPtr;
        if ((objPtr == NULL) || (objPtr->init != RK_TRUE))
        {
            return (RK_FALSE);
        }
        outPtr->objID = slotPtr->objID;
        kTraceNameCopy_(outPtr->objName, objPtr->objName);
        outPtr->objPtr = objPtr;
        kTraceOwnerNameCopy_(outPtr->ownerName, objPtr->task);
        outPtr->ownerPtr = objPtr->task;
        outPtr->buffered = objPtr->mesgQueue.size;
        outPtr->capacity = 0UL; /* Pool availability bounds the inbox. */
        outPtr->waitingSenders = 0UL;
        outPtr->waitingReceivers = objPtr->waitingReceivers.size;
        outPtr->waitingRequesters = (objPtr->allocDestPtr != NULL) ? 1UL : 0UL;
        outPtr->active = (objPtr->ownedMesgList.size != 0UL) ? 1U : 0U;
        return (RK_TRUE);
    }
#endif
#if (RK_CONF_SYNCH_MESG == ON)
    if (slotPtr->objID == RK_CHANNEL_KOBJ_ID)
    {
        RK_CHANNEL const *const objPtr = (RK_CHANNEL const *)slotPtr->objPtr;
        if ((objPtr == NULL) || (objPtr->init != RK_TRUE))
            return (RK_FALSE);
        outPtr->objID = slotPtr->objID;
        kTraceNameCopy_(outPtr->objName, objPtr->objName);
        outPtr->objPtr = objPtr;
        kTraceOwnerNameCopy_(outPtr->ownerName, objPtr->receiver);
        outPtr->ownerPtr = objPtr->receiver;
        outPtr->buffered = 0UL;
        outPtr->capacity = 0UL;
        outPtr->waitingSenders = (objPtr->state == RK_CHANNEL_QUEUED &&
                                 objPtr->mode == SYNCH_SEND) ? 1UL : 0UL;
        outPtr->waitingReceivers = objPtr->receiverWaiting ? 1UL : 0UL;
        outPtr->waitingRequesters = (objPtr->state == RK_CHANNEL_QUEUED &&
                                    objPtr->mode == SYNCH_INVOCATION) ? 1UL : 0UL;
        outPtr->active = ((objPtr->state == RK_CHANNEL_ACTIVE) ||
                          (objPtr->state == RK_CHANNEL_REPLIED) ||
                          (objPtr->state == RK_CHANNEL_ABANDONED)) ? 1U : 0U;
        return (RK_TRUE);
    }
#endif
    return (RK_FALSE);
}
#endif

#if ((RK_CONF_SEMAPHORE == ON) || (RK_CONF_MUTEX == ON))
/* Snapshot the owner, availability, protocol, and waiters of a semaphore or
 * mutex. */
static RK_BOOL kTraceSyncInfoFromSlot_(
    RK_TRACE_OBJECT_SLOT const *const slotPtr,
    RK_TRACE_SYNC_INFO *const outPtr)
{
    if ((slotPtr == NULL) || (outPtr == NULL))
    {
        return (RK_FALSE);
    }

#if (RK_CONF_SEMAPHORE == ON)
    if (slotPtr->objID == RK_SEMAPHORE_KOBJ_ID)
    {
        RK_SEMAPHORE const *objPtr = (RK_SEMAPHORE const *)slotPtr->objPtr;
        if ((objPtr == NULL) || (objPtr->init != RK_TRUE))
        {
            return (RK_FALSE);
        }
        outPtr->objID = slotPtr->objID;
        kTraceNameCopy_(outPtr->objName, objPtr->objName);
        outPtr->objPtr = objPtr;
        kTraceOwnerNameCopy_(outPtr->ownerName, NULL);
        outPtr->ownerPtr = NULL;
        outPtr->locked = 0U;
        outPtr->value = objPtr->value;
        outPtr->maxValue = objPtr->maxValue;
        outPtr->protocol = 0U;
        outPtr->waitingTasks = objPtr->waitingQueue.size;
        return (RK_TRUE);
    }
#endif
#if (RK_CONF_MUTEX == ON)
    if (slotPtr->objID == RK_MUTEX_KOBJ_ID)
    {
        RK_MUTEX const *objPtr = (RK_MUTEX const *)slotPtr->objPtr;
        if ((objPtr == NULL) || (objPtr->init != RK_TRUE))
        {
            return (RK_FALSE);
        }
        outPtr->objID = slotPtr->objID;
        kTraceNameCopy_(outPtr->objName, objPtr->objName);
        outPtr->objPtr = objPtr;
        kTraceOwnerNameCopy_(outPtr->ownerName, objPtr->ownerPtr);
        outPtr->ownerPtr = objPtr->ownerPtr;
        outPtr->locked = objPtr->lock;
        outPtr->value = (objPtr->lock == RK_FALSE) ? 1U : 0U;
        outPtr->maxValue = 1U;
        outPtr->protocol = objPtr->protocol;
        outPtr->waitingTasks = objPtr->waitingQueue.size;
        return (RK_TRUE);
    }
#endif
    return (RK_FALSE);
}
#endif

#if (RK_CONF_CALLOUT_TIMER == ON)
/* Snapshot the callout's configuration, active state, and remaining delay. */
static RK_BOOL kTraceTimerInfoFromSlot_(
    RK_TRACE_OBJECT_SLOT const *const slotPtr,
    RK_TRACE_TIMER_INFO *const outPtr)
{
    if ((slotPtr == NULL) || (outPtr == NULL) ||
        (slotPtr->objID != RK_TIMER_KOBJ_ID))
    {
        return (RK_FALSE);
    }

    RK_TIMER const *timerPtr = (RK_TIMER const *)slotPtr->objPtr;
    if ((timerPtr == NULL) || (timerPtr->init != RK_TRUE))
    {
        return (RK_FALSE);
    }

    outPtr->objID = slotPtr->objID;
    kTraceNameCopy_(outPtr->objName, timerPtr->objName);
    outPtr->objPtr = timerPtr;
    outPtr->active = kTimeoutNodeIsArmed(&timerPtr->timeoutNode);
    outPtr->reload = timerPtr->reload;
    outPtr->phase = timerPtr->phase;
    outPtr->period = timerPtr->period;
    outPtr->remainingTicks = kTraceTimerRemaining_(timerPtr);
    outPtr->argsPtr = timerPtr->argsPtr;
    return (RK_TRUE);
}
#endif

#if (RK_TRACE_HAS_IPC == ON)
/* Check that a task is initialised and its identifier is within the task
 * table. */
static RK_BOOL kTraceTaskIsValid_(RK_TCB const *const taskPtr)
{
    return (((taskPtr != NULL) && (taskPtr->init == RK_TRUE) &&
             (taskPtr->tid < RK_NTHREADS))
                ? RK_TRUE
                : RK_FALSE);
}

/* Set default values and placeholders for an IPC report row. */
static VOID kTraceIpcRowInit_(RK_TRACE_IPC_ROW *const rowPtr)
{
    if (rowPtr == NULL)
    {
        return;
    }

    rowPtr->valid = RK_FALSE;
    rowPtr->tid = UINT8_MAX;
    kTraceNameCopy_(rowPtr->taskName, "-");
    rowPtr->status = RK_TCB_INITIALISED;
    rowPtr->ipcNamePtr = "-";
    kTraceNameCopy_(rowPtr->serverName, "-");
    rowPtr->serverValid = RK_FALSE;
    rowPtr->serverPriority = 0U;
    rowPtr->serverNominal = 0U;
    kTraceNameCopy_(rowPtr->peerName, "-");
    rowPtr->peerValid = RK_FALSE;
    rowPtr->taskPriority = 0U;
    rowPtr->taskNominal = 0U;
    rowPtr->stateNamePtr = "-";
    rowPtr->bytes = 0UL;
    rowPtr->callWaiters = 0UL;
    rowPtr->acceptWaiters = 0UL;
    rowPtr->sendWaiters = 0UL;
    rowPtr->active = 0U;
}

/* Copy the task's identity, status, and priorities into an IPC report row. */
static VOID kTraceIpcRowTaskSet_(RK_TRACE_IPC_ROW *const rowPtr,
                                 RK_TCB const *const taskPtr)
{
    if ((rowPtr == NULL) || (kTraceTaskIsValid_(taskPtr) == RK_FALSE))
    {
        return;
    }

    rowPtr->valid = RK_TRUE;
    rowPtr->tid = taskPtr->tid;
    kTraceNameCopy_(rowPtr->taskName, taskPtr->taskName);
    rowPtr->status = taskPtr->status;
    rowPtr->taskPriority = taskPtr->priority;
    rowPtr->taskNominal = taskPtr->prioNominal;
}

/* Copy the server's name and priorities into an IPC report row. */
static VOID kTraceIpcRowServerSet_(RK_TRACE_IPC_ROW *const rowPtr,
                                   RK_TCB const *const serverPtr)
{
    if ((rowPtr == NULL) || (kTraceTaskIsValid_(serverPtr) == RK_FALSE))
    {
        return;
    }

    rowPtr->serverValid = RK_TRUE;
    kTraceNameCopy_(rowPtr->serverName, serverPtr->taskName);
    rowPtr->serverPriority = serverPtr->priority;
    rowPtr->serverNominal = serverPtr->prioNominal;
}

/* Copy the peer's name into an IPC report row when the peer is valid. */
static VOID kTraceIpcRowPeerSet_(RK_TRACE_IPC_ROW *const rowPtr,
                                 RK_TCB const *const peerPtr)
{
    if ((rowPtr == NULL) || (kTraceTaskIsValid_(peerPtr) == RK_FALSE))
    {
        return;
    }

    rowPtr->peerValid = RK_TRUE;
    kTraceNameCopy_(rowPtr->peerName, peerPtr->taskName);
}

#if (RK_CONF_ASYNCH_MESG == ON)
/* Get the oldest queued message from a task's asynchronous endpoint. */
static RK_MESG const *kTraceFirstAsynchMesg_(RK_TCB const *const taskPtr)
{
    if ((taskPtr == NULL) || (taskPtr->mesgEndpointPtr == NULL) ||
        (taskPtr->mesgEndpointPtr->mesgQueue.size == 0UL))
    {
        return (NULL);
    }

    return (K_GET_CONTAINER_ADDR(taskPtr->mesgEndpointPtr->mesgQueue.listDummy.nextPtr,
                                 RK_MESG, mesgNode));
}

/* Snapshot a receive-capable endpoint's queued messages, sender filter, and
 * receive wait. */
static RK_BOOL kTraceFillAsynchMesgEndpointRow_(
    RK_TCB const *const taskPtr,
    RK_TRACE_IPC_ROW *const rowPtr)
{
    RK_MESG const *mesgPtr = NULL;

    if ((rowPtr == NULL) || (kTraceTaskIsValid_(taskPtr) == RK_FALSE) ||
        (taskPtr->mesgEndpointPtr == NULL) ||
        (taskPtr->mesgEndpointPtr->init != RK_TRUE) ||
        (taskPtr->mesgEndpointPtr->mode != RK_MESG_SEND_RECV))
    {
        return (RK_FALSE);
    }

    kTraceIpcRowInit_(rowPtr);
    kTraceIpcRowTaskSet_(rowPtr, taskPtr);
    kTraceIpcRowServerSet_(rowPtr, taskPtr);
    rowPtr->ipcNamePtr = taskPtr->mesgEndpointPtr->objName;
    rowPtr->callWaiters = taskPtr->mesgEndpointPtr->mesgQueue.size;
    rowPtr->acceptWaiters = taskPtr->mesgEndpointPtr->waitingReceivers.size;

    mesgPtr = kTraceFirstAsynchMesg_(taskPtr);
    if (mesgPtr != NULL)
    {
        rowPtr->stateNamePtr = "queued";
        rowPtr->bytes = mesgPtr->payloadBytes;
        rowPtr->active = 1U;
        if ((mesgPtr->sender != NULL) &&
            (mesgPtr->senderPid == mesgPtr->sender->tid))
        {
            kTraceIpcRowPeerSet_(rowPtr, mesgPtr->sender);
        }
    }
    else if (taskPtr->mesgEndpointPtr->waitDestPtr != NULL)
    {
        rowPtr->stateNamePtr = "recvwait";
        rowPtr->active =
            (taskPtr->mesgEndpointPtr->waitingReceivers.size > 0UL) ? 1U : 0U;
        if ((taskPtr->mesgEndpointPtr->waitSenderPtr != NULL) &&
            (taskPtr->mesgEndpointPtr->waitSenderPtr != RK_ANY_TASK))
        {
            kTraceIpcRowPeerSet_(rowPtr,
                                 taskPtr->mesgEndpointPtr->waitSenderPtr);
        }
    }
    else
    {
        rowPtr->stateNamePtr = "idle";
    }

    return (RK_TRUE);
}
#endif

#if (RK_CONF_SYNCH_MESG == ON)
/* Map the channel's transaction and receiver-wait state to a console label. */
static CHAR const *kTraceChannelState_(RK_CHANNEL const *const kobj)
{
    switch (kobj->state)
    {
        case RK_CHANNEL_QUEUED: return ("queued");
        case RK_CHANNEL_ACTIVE: return ("active");
        case RK_CHANNEL_ABANDONED: return ("abandon");
        case RK_CHANNEL_REPLIED: return ("replied");
        default: return (kobj->receiverWaiting ? "recvwait" : "idle");
    }
}

/* Snapshot a task's pending channel send or call and its receiver. */
static RK_BOOL kTraceFillChannelSenderRow_(
    RK_TCB const *const taskPtr, RK_TRACE_IPC_ROW *const rowPtr)
{
    if ((rowPtr == NULL) || (kTraceTaskIsValid_(taskPtr) == RK_FALSE))
        return (RK_FALSE);
    RK_NODE const *nodePtr = taskPtr->channelList.listDummy.nextPtr;
    while (nodePtr != &taskPtr->channelList.listDummy)
    {
        RK_CHANNEL const *const kobj =
            K_GET_CONTAINER_ADDR(nodePtr, RK_CHANNEL_BINDING, node)->channelPtr;
        if ((kobj->sender == taskPtr) && (kobj->state != RK_CHANNEL_IDLE))
        {
            kTraceIpcRowInit_(rowPtr);
            kTraceIpcRowTaskSet_(rowPtr, taskPtr);
            kTraceIpcRowServerSet_(rowPtr, kobj->receiver);
            rowPtr->ipcNamePtr = (kobj->mode == SYNCH_SEND) ?
                                "chan-send" : "chan-call";
            rowPtr->stateNamePtr = kTraceChannelState_(kobj);
            rowPtr->bytes = kobj->requestBytes;
            rowPtr->sendWaiters = (kobj->mode == SYNCH_SEND) ? 1UL : 0UL;
            rowPtr->callWaiters = (kobj->state == RK_CHANNEL_QUEUED &&
                                   kobj->mode == SYNCH_INVOCATION) ? 1UL : 0UL;
            rowPtr->active = ((kobj->state == RK_CHANNEL_ACTIVE) ||
                              (kobj->state == RK_CHANNEL_REPLIED)) ? 1U : 0U;
            return (RK_TRUE);
        }
        nodePtr = nodePtr->nextPtr;
    }
    return (RK_FALSE);
}

/* Snapshot a task's channel bindings, current transactions, and waiter
 * counts. */
static RK_BOOL kTraceFillChannelReceiverRow_(
    RK_TCB const *const taskPtr, RK_TRACE_IPC_ROW *const rowPtr)
{
    if ((rowPtr == NULL) || (kTraceTaskIsValid_(taskPtr) == RK_FALSE))
        return (RK_FALSE);
    RK_BOOL found = RK_FALSE;
    kTraceIpcRowInit_(rowPtr);
    kTraceIpcRowTaskSet_(rowPtr, taskPtr);
    kTraceIpcRowServerSet_(rowPtr, taskPtr);
    rowPtr->stateNamePtr = "idle";
    RK_NODE const *nodePtr = taskPtr->channelList.listDummy.nextPtr;
    while (nodePtr != &taskPtr->channelList.listDummy)
    {
        RK_CHANNEL const *const kobj =
            K_GET_CONTAINER_ADDR(nodePtr, RK_CHANNEL_BINDING, node)->channelPtr;
        if (kobj->receiver == taskPtr)
        {
            found = RK_TRUE;
            rowPtr->ipcNamePtr = (kobj->mode == SYNCH_SEND) ?
                                "chan-recv" : "chan-serv";
            if (kobj->state == RK_CHANNEL_QUEUED)
            {
                if (kobj->mode == SYNCH_SEND)
                    rowPtr->sendWaiters++;
                else
                    rowPtr->callWaiters++;
            }
            if (kobj->receiverWaiting)
                rowPtr->acceptWaiters++;
            if ((kobj->state == RK_CHANNEL_ACTIVE) ||
                (kobj->state == RK_CHANNEL_REPLIED))
                rowPtr->active = 1U;
            if ((kobj->state != RK_CHANNEL_IDLE) || kobj->receiverWaiting)
            {
                rowPtr->stateNamePtr = kTraceChannelState_(kobj);
                rowPtr->bytes = kobj->requestBytes;
                kTraceIpcRowPeerSet_(rowPtr, kobj->sender);
            }
        }
        nodePtr = nodePtr->nextPtr;
    }
    return (found);
}
#endif

/* Print the column labels for the IPC report. */
static VOID kTracePrintKipcHeader_(VOID)
{
    kTracePrintf_("\r\nPID TASK     ST     IPC       SERVER   SVEF SVNOM PEER     TPR TNOM STATE    BYTES PENDQ WAITQ SENDQ ACT\r\n");
}

/* Print one valid IPC snapshot row and render placeholders for an absent
 * server. */
static VOID kTracePrintKipcRow_(RK_TRACE_IPC_ROW const *const rowPtr)
{
    if ((rowPtr == NULL) || (rowPtr->valid == RK_FALSE))
    {
        return;
    }

    if (rowPtr->serverValid == RK_TRUE)
    {
        kTracePrintf_("%3u %-8s %-6s %-9s %-8s %4u %5u %-8s %3u %4u %-8s %5lu %5lu %4lu %5lu %3u\r\n",
               rowPtr->tid, rowPtr->taskName, kTraceStatusName_(rowPtr->status),
               rowPtr->ipcNamePtr, rowPtr->serverName,
               rowPtr->serverPriority, rowPtr->serverNominal,
               rowPtr->peerName, rowPtr->taskPriority,
               rowPtr->taskNominal, rowPtr->stateNamePtr,
               rowPtr->bytes, rowPtr->callWaiters,
               rowPtr->acceptWaiters, rowPtr->sendWaiters,
               rowPtr->active);
    }
    else
    {
        kTracePrintf_("%3u %-8s %-6s %-9s %-8s %4s %5s %-8s %3u %4u %-8s %5lu %5lu %4lu %5lu %3u\r\n",
               rowPtr->tid, rowPtr->taskName, kTraceStatusName_(rowPtr->status),
               rowPtr->ipcNamePtr, rowPtr->serverName, "-", "-",
               rowPtr->peerName, rowPtr->taskPriority,
               rowPtr->taskNominal, rowPtr->stateNamePtr,
               rowPtr->bytes, rowPtr->callWaiters,
               rowPtr->acceptWaiters, rowPtr->sendWaiters,
               rowPtr->active);
    }
}

/* Snapshot each task's endpoints and channels, then print its IPC rows
 * outside the critical section. */
static VOID kTracePrintKipc_(VOID)
{
    RK_BOOL any = RK_FALSE;

    kTracePrintKipcHeader_();

    for (UINT i = 0U; i < RK_NTHREADS; i++)
    {

#if (RK_CONF_SYNCH_MESG == ON)
        RK_TRACE_IPC_ROW synchMesgSenderRow;
        RK_TRACE_IPC_ROW synchMesgReceiverRow;
        RK_BOOL synchMesgSenderValid = RK_FALSE;
        RK_BOOL synchMesgReceiverValid = RK_FALSE;
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
        RK_TRACE_IPC_ROW asynchMesgEndpointRow;
        RK_BOOL asynchMesgEndpointValid = RK_FALSE;
#endif

        RK_CR_AREA
        RK_CR_ENTER
        RK_TCB const *taskPtr = &RK_gTcbs[i];

#if (RK_CONF_ASYNCH_MESG == ON)
        asynchMesgEndpointValid =
            kTraceFillAsynchMesgEndpointRow_(taskPtr,
                                             &asynchMesgEndpointRow);
#endif
#if (RK_CONF_SYNCH_MESG == ON)
        synchMesgSenderValid =
            kTraceFillChannelSenderRow_(taskPtr, &synchMesgSenderRow);
        synchMesgReceiverValid =
            kTraceFillChannelReceiverRow_(taskPtr, &synchMesgReceiverRow);
#endif
        RK_CR_EXIT
#if (RK_CONF_ASYNCH_MESG == ON)
        if (asynchMesgEndpointValid == RK_TRUE)
        {
            kTracePrintKipcRow_(&asynchMesgEndpointRow);
            any = RK_TRUE;
        }
#endif
#if (RK_CONF_SYNCH_MESG == ON)
        if (synchMesgSenderValid == RK_TRUE)
        {
            kTracePrintKipcRow_(&synchMesgSenderRow);
            any = RK_TRUE;
        }
        if (synchMesgReceiverValid == RK_TRUE)
        {
            kTracePrintKipcRow_(&synchMesgReceiverRow);
            any = RK_TRUE;
        }
#endif
    }

    if (any == RK_FALSE)
    {
        kTracePrintf_("(no task-backed IPC state)\r\n");
    }
}
#endif

/* List the console commands enabled by this build. */
static VOID kTracePrintHelp_(VOID)
{
    kTracePrintf_("\r\nktrace commands:\r\n");
    kTracePrintf_("  top\r\n");
    kTracePrintf_("  list kobjects\r\n");
#if (RK_TRACE_HAS_MESG_OBJECTS == ON)
    kTracePrintf_("  list kmesg\r\n");
#endif
#if (RK_TRACE_HAS_IPC == ON)
    kTracePrintf_("  list kipc\r\n");
#endif
#if ((RK_CONF_SEMAPHORE == ON) || (RK_CONF_MUTEX == ON))
    kTracePrintf_("  list ksema\r\n");
#endif
    kTracePrintf_("  list kmem\r\n");
#if (RK_CONF_SLEEP_QUEUE == ON)
    kTracePrintf_("  list ksleepq\r\n");
#endif
#if (RK_CONF_MRM == ON)
    kTracePrintf_("  list kmrm\r\n");
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
    kTracePrintf_("  list ktimers\r\n");
    kTracePrintf_("  list ktimerq\r\n");
#endif
    kTracePrintf_("  hist [object-name|task/name|task/tid]\r\n");
    kTracePrintf_("  history [object-name|task/name|task/tid]\r\n");
#if (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U)
    kTracePrintf_("  dump [frames]\r\n");
#endif
    kTracePrintf_("  capture  (frames, task snapshot and retained histories)\r\n");
    kTracePrintf_("  help\r\n");
}

/* Print the task snapshot with scheduling, CPU accounting, event, and stack
 * information. */
static VOID kTracePrintTop_(VOID)
{
    kTracePrintf_("\r\nPID NAME     ST     PRIO NOM RUNS  PCHG OVR   LOST CPU%% TICKS OWNMTX STACK     FIRST    LAST     LOWSP    EVCUR    EVREQ    EVOP\r\n");
    for (UINT i = 0U; i < RK_NTHREADS; i++)
    {
        RK_BOOL valid = RK_FALSE;
        RK_TRACE_TASK_INFO info;

        RK_CR_AREA
        RK_CR_ENTER
        RK_TCB const *taskPtr = &RK_gTcbs[i];
        if (taskPtr->init == RK_TRUE)
        {
            info.taskHandle = (RK_TASK_HANDLE)taskPtr;
            info.tid = taskPtr->tid;
            for (UINT n = 0U; n < RK_OBJ_MAX_NAME_LEN; n++)
            {
                info.name[n] = taskPtr->taskName[n];
            }
            info.status = taskPtr->status;
            info.priority = taskPtr->priority;
            info.prioNominal = taskPtr->prioNominal;
            info.runCnt = taskPtr->runCnt;
            info.lostSignals = taskPtr->lostSignals;
            info.prioChanges = tracePrioChanges[i];
#if ((RK_CONF_SLEEP_RELEASE == ON) || (RK_CONF_SLEEP_UNTIL == ON))
            info.overrunCount = taskPtr->overrunCount;
#else
            info.overrunCount = 0UL;
#endif
#if (RK_CONF_MUTEX == ON)
            info.ownedMutexes = taskPtr->ownedMutexList.size;
#else
            info.ownedMutexes = 0UL;
#endif
            info.eventCurr = taskPtr->flagsCurr;
            info.eventReq = 0UL;
            info.eventOpt = 0U;
            if (taskPtr->status == RK_SLEEPING_EV_FLAG)
            {
                info.eventReq = taskPtr->flagsReq;
                info.eventOpt = taskPtr->flagsOpt;
            }
            info.cpuTicks = traceTaskTicks[i];
            info.cpuPct = 0U;
            if (traceWindowTicks > 0UL)
            {
                info.cpuPct =
                    (UINT)((traceTaskTicks[i] * 100UL) / traceWindowTicks);
            }
            RK_STACK const firstUsedIndex = kTraceStackFirstUsedIndex_(taskPtr);
            info.stackFreeWords = kTraceStackFreeFromIndex_(firstUsedIndex);
            info.stackSizeWords = taskPtr->stackSize;
            info.stackFirstPtr = kTraceStackWordPtr_(taskPtr, 0U);
            info.stackLastPtr = kTraceStackLastPtr_(taskPtr);
            info.stackLowWaterPtr = kTraceStackWordPtr_(taskPtr, firstUsedIndex);
            valid = RK_TRUE;
        }
        RK_CR_EXIT

        if (valid == RK_FALSE)
        {
            continue;
        }

        kTracePrintf_("%3u %-8s %-6s %4u %3u %5lu %4lu %5lu %4lu %3u %5lu %6lu %4u/%-4u %08lx %08lx %08lx %08lx %08lx %-4s\r\n",
               info.tid, info.name, kTraceStatusName_(info.status),
               info.priority, info.prioNominal, info.runCnt,
               info.prioChanges, info.overrunCount, info.lostSignals, info.cpuPct,
               info.cpuTicks, info.ownedMutexes, info.stackFreeWords,
               info.stackSizeWords,
               (unsigned long)info.stackFirstPtr,
               (unsigned long)info.stackLastPtr,
               (unsigned long)info.stackLowWaterPtr,
               (unsigned long)info.eventCurr, (unsigned long)info.eventReq,
               kTraceEventOptName_(info.eventOpt));
    }
}

#if (RK_TRACE_HAS_MESG_OBJECTS == ON)
/* Print the registered message objects with their buffer occupancy and
 * waiters. */
static VOID kTracePrintKmesg_(VOID)
{
    kTracePrintf_("\r\nTYPE  NAME     OWNER    BUF/CAP SEND RECV REQ ACTIVE\r\n");
    for (UINT i = 0U; i < RK_CONF_TRACE_MAX_OBJECTS; i++)
    {
        RK_TRACE_OBJECT_INFO info;
        RK_BOOL valid = RK_FALSE;

        RK_CR_AREA
        RK_CR_ENTER
        if (i < traceObjectCount)
        {
            valid = kTraceMesgInfoFromSlot_(&traceObjects[i], &info);
        }
        RK_CR_EXIT

        if ((i >= traceObjectCount) || (valid == RK_FALSE))
        {
            continue;
        }

        kTracePrintf_("%-5s %-8s %-8s %3lu/%-3lu %4lu %4lu %3lu %6u\r\n",
               kTraceObjName_(info.objID), info.objName,
               info.ownerName, info.buffered, info.capacity,
               info.waitingSenders, info.waitingReceivers,
               info.waitingRequesters, info.active);
    }
}
#endif

/* List registered objects with their retained event counts and latest
 * traced operation. */
static VOID kTracePrintKobjects_(VOID)
{
    kTracePrintf_("\r\nTYPE  NAME     EVENTS LASTOP\r\n");
    for (UINT i = 0U; i < RK_CONF_TRACE_MAX_OBJECTS; i++)
    {
        RK_OBJ_ID objID = RK_INVALID_KOBJ;
        UINT count = 0U;
        RK_TRACE_OP op = 0U;
        CHAR const *namePtr = "?";

        RK_CR_AREA
        RK_CR_ENTER
        if (i < traceObjectCount)
        {
            RK_TRACE_OBJECT_SLOT const *slotPtr = &traceObjects[i];
            objID = slotPtr->objID;
            count = slotPtr->recordCount;
            namePtr = kTraceSlotObjName_(slotPtr);
            if (slotPtr->recordCount > 0U)
            {
                UINT idx = (slotPtr->recordHead + RK_CONF_TRACE_RECORD_DEPTH -
                            1U) %
                           RK_CONF_TRACE_RECORD_DEPTH;
                op = (RK_TRACE_OP)slotPtr->records[idx].op;
            }
        }
        RK_CR_EXIT

        if (i >= traceObjectCount)
        {
            continue;
        }

        kTracePrintf_("%-5s %-8s %6u %-8s\r\n",
               kTraceObjName_(objID), namePtr, count, kTraceOpName_(op));
    }
}

/* List memory partitions with their block usage and waiters. */
static VOID kTracePrintKmem_(VOID)
{
#if (RK_CONF_ASYNCH_MESG == ON)
    kTracePrintf_("\r\nNAME     BLKSZ FREE/MAX WAIT CEIL POOL\r\n");
#else
    kTracePrintf_("\r\nNAME     BLKSZ FREE/MAX WAIT POOL\r\n");
#endif
    for (UINT i = 0U; i < RK_CONF_TRACE_MAX_OBJECTS; i++)
    {
        RK_MEM_PARTITION const *objPtr = NULL;
        CHAR name[RK_NAME_SIZE];
        ULONG blkSize = 0UL;
        ULONG freeBlocks = 0UL;
        ULONG maxBlocks = 0UL;
        ULONG waiting = 0UL;
#if (RK_CONF_ASYNCH_MESG == ON)
        RK_PRIO ceiling = RK_MESG_PRIO_CEILING_NONE;
        RK_BOOL ceilingEnabled = RK_FALSE;
#endif
        VOID *poolPtr = NULL;

        name[0] = '\0';
        RK_CR_AREA
        RK_CR_ENTER
        if ((i < traceObjectCount) &&
            (traceObjects[i].objID == RK_MEMALLOC_KOBJ_ID))
        {
            objPtr = (RK_MEM_PARTITION const *)traceObjects[i].objPtr;
            if ((objPtr != NULL) && (objPtr->init == RK_TRUE))
            {
                kTraceNameCopy_(name, objPtr->objName);
                blkSize = objPtr->blkSize;
                freeBlocks = objPtr->nFreeBlocks;
                maxBlocks = objPtr->nMaxBlocks;
                waiting = objPtr->waitingQueue.size;
#if (RK_CONF_ASYNCH_MESG == ON)
                /* Report the pool ceiling configured by kMesgPoolInit(). */
                ceiling = objPtr->mesgPrioCeiling;
                ceilingEnabled = objPtr->mesgPrioCeilingEnabled;
#endif
                poolPtr = objPtr->poolPtr;
            }
        }
        RK_CR_EXIT

        if (objPtr == NULL)
        {
            continue;
        }

#if (RK_CONF_ASYNCH_MESG == ON)
        if (ceilingEnabled == RK_TRUE)
        {
            kTracePrintf_("%-8s %5lu %4lu/%-4lu %4lu %4u %p\r\n",
                   name, blkSize, freeBlocks, maxBlocks, waiting, ceiling,
                   poolPtr);
        }
        else
        {
            kTracePrintf_("%-8s %5lu %4lu/%-4lu %4lu %4s %p\r\n",
                   name, blkSize, freeBlocks, maxBlocks, waiting, "-",
                   poolPtr);
        }
#else
        kTracePrintf_("%-8s %5lu %4lu/%-4lu %4lu %p\r\n",
               name, blkSize, freeBlocks, maxBlocks, waiting, poolPtr);
#endif
    }
}

#if ((RK_CONF_SEMAPHORE == ON) || (RK_CONF_MUTEX == ON))
/* Print the registered semaphores and mutexes with their availability,
 * owners, and waiters. */
static VOID kTracePrintKsema_(VOID)
{
    kTracePrintf_("\r\nTYPE  NAME     OWNER    LOCK VAL MAX PR WAIT\r\n");
    for (UINT i = 0U; i < RK_CONF_TRACE_MAX_OBJECTS; i++)
    {
        RK_TRACE_SYNC_INFO info;
        RK_BOOL valid = RK_FALSE;

        RK_CR_AREA
        RK_CR_ENTER
        if (i < traceObjectCount)
        {
            valid = kTraceSyncInfoFromSlot_(&traceObjects[i], &info);
        }
        RK_CR_EXIT

        if ((i >= traceObjectCount) || (valid == RK_FALSE))
        {
            continue;
        }

        kTracePrintf_("%-5s %-8s %-8s %4u %3u %3u %2u %4lu\r\n",
               kTraceObjName_(info.objID), info.objName,
               info.ownerName, info.locked, info.value,
               info.maxValue, info.protocol, info.waitingTasks);
    }
}
#endif

#if (RK_CONF_SLEEP_QUEUE == ON)
/* List registered sleep queues with their waiter counts and lost signals. */
static VOID kTracePrintKsleepq_(VOID)
{
    kTracePrintf_("\r\nNAME     WAIT LOST\r\n");
    for (UINT i = 0U; i < RK_CONF_TRACE_MAX_OBJECTS; i++)
    {
        RK_SLEEP_QUEUE const *objPtr = NULL;
        CHAR name[RK_NAME_SIZE];
        ULONG waiting = 0UL;
        ULONG lostSignals = 0UL;

        name[0] = '\0';
        RK_CR_AREA
        RK_CR_ENTER
        if ((i < traceObjectCount) &&
            (traceObjects[i].objID == RK_SLEEPQ_KOBJ_ID))
        {
            objPtr = (RK_SLEEP_QUEUE const *)traceObjects[i].objPtr;
            if ((objPtr != NULL) && (objPtr->init == RK_TRUE))
            {
                kTraceNameCopy_(name, objPtr->objName);
                waiting = objPtr->waitingQueue.size;
                lostSignals = objPtr->lostSignals;
            }
        }
        RK_CR_EXIT

        if (objPtr == NULL)
        {
            continue;
        }

        kTracePrintf_("%-8s %4lu %4lu\r\n", name, waiting, lostSignals);
    }
}
#endif

#if (RK_CONF_MRM == ON)
/* Print each MRM object's message size and descriptor and payload pool
 * usage. */
static VOID kTracePrintKmrm_(VOID)
{
    kTracePrintf_("\r\nNAME     WORDS CUR BUF   DATA\r\n");
    for (UINT i = 0U; i < RK_CONF_TRACE_MAX_OBJECTS; i++)
    {
        RK_MRM const *objPtr = NULL;
        CHAR name[RK_NAME_SIZE];
        ULONG words = 0UL;
        UINT current = 0U;
        ULONG bufFree = 0UL;
        ULONG bufMax = 0UL;
        ULONG dataFree = 0UL;
        ULONG dataMax = 0UL;

        name[0] = '\0';
        RK_CR_AREA
        RK_CR_ENTER
        if ((i < traceObjectCount) &&
            (traceObjects[i].objID == RK_MRM_KOBJ_ID))
        {
            objPtr = (RK_MRM const *)traceObjects[i].objPtr;
            if ((objPtr != NULL) && (objPtr->init == RK_TRUE))
            {
                kTraceNameCopy_(name, objPtr->objName);
                words = objPtr->size;
                current = (objPtr->currBufPtr != NULL) ? 1U : 0U;
                bufFree = objPtr->mrmMem.nFreeBlocks;
                bufMax = objPtr->mrmMem.nMaxBlocks;
                dataFree = objPtr->mrmDataMem.nFreeBlocks;
                dataMax = objPtr->mrmDataMem.nMaxBlocks;
            }
        }
        RK_CR_EXIT

        if (objPtr == NULL)
        {
            continue;
        }

        kTracePrintf_("%-8s %5lu %3u %3lu/%-3lu %3lu/%-3lu\r\n",
               name, words, current, bufFree, bufMax, dataFree, dataMax);
    }
}
#endif

#if (RK_CONF_CALLOUT_TIMER == ON)
/* List callouts with their active state, phase, period, remaining ticks,
 * and arguments. */
static VOID kTracePrintKtimers_(VOID)
{
    kTracePrintf_("\r\nNAME     ACT RLD PHASE PERIOD REMAIN ARGS\r\n");
    for (UINT i = 0U; i < RK_CONF_TRACE_MAX_OBJECTS; i++)
    {
        RK_TRACE_TIMER_INFO info;
        RK_BOOL valid = RK_FALSE;

        RK_CR_AREA
        RK_CR_ENTER
        if (i < traceObjectCount)
        {
            valid = kTraceTimerInfoFromSlot_(&traceObjects[i], &info);
        }
        RK_CR_EXIT

        if ((i >= traceObjectCount) || (valid == RK_FALSE))
        {
            continue;
        }

        kTracePrintf_("%-8s %3u %3u %5lu %6lu %6lu %p\r\n",
               info.objName, info.active, info.reload,
               info.phase, info.period, info.remainingTicks,
               info.argsPtr);
    }
}

/* Print the active callout delta list in deadline order with cumulative
 * ticks. */
static VOID kTracePrintKtimerq_(VOID)
{
    RK_TICK acc = 0UL;
    UINT idx = 0U;

    kTracePrintf_("\r\nIDX NAME     DELTA ACCUM PHASE PERIOD NEXT (TICKS)\r\n");

    RK_CR_AREA
    RK_CR_ENTER
    RK_TIMEOUT_NODE const *nodePtr =
        (RK_TIMEOUT_NODE const *)RK_gTimerListHeadPtr;
    while (nodePtr != NULL)
    {
        RK_TIMER const *timerPtr =
            K_GET_CONTAINER_ADDR(nodePtr, RK_TIMER, timeoutNode);
        acc += nodePtr->dtick;
        kTracePrintf_("%3u %-8s %5lu %5lu %5lu %6lu %lu\r\n",
               idx, timerPtr->objName, nodePtr->dtick, acc,
               timerPtr->phase, timerPtr->period, timerPtr->nextTime);
        nodePtr = nodePtr->nextPtr;
        idx++;
    }
    RK_CR_EXIT
}
#endif

/* Print the retained history for one object from its oldest record onward. */
static VOID kTracePrintHistSlot_(RK_TRACE_OBJECT_SLOT const *const slotPtr)
{
    if (slotPtr == NULL)
    {
        return;
    }

    UINT count = 0U;
    UINT start = 0U;
    CHAR const *namePtr = NULL;
    RK_OBJ_ID objID = RK_INVALID_KOBJ;

    RK_CR_AREA
    RK_CR_ENTER
    count = slotPtr->recordCount;
    if (slotPtr->recordCount == RK_CONF_TRACE_RECORD_DEPTH)
    {
        start = slotPtr->recordHead;
    }
    namePtr = kTraceSlotObjName_(slotPtr);
    objID = slotPtr->objID;
    RK_CR_EXIT

    kTracePrintf_("\r\nhistory %s/%s\r\n", kTraceObjName_(objID), namePtr);
    kTracePrintf_("TICK     CYCLE    TASK     OP       RET VAL\r\n");

    for (UINT i = 0U; i < count; i++)
    {
        RK_TRACE_RECORD_INFO record;
        RK_CR_ENTER
        UINT const idx = (start + i) % RK_CONF_TRACE_RECORD_DEPTH;
        record = slotPtr->records[idx];
        RK_CR_EXIT

        kTracePrintf_("%8lu %8lu %-8s %-8s %4d %lu\r\n",
               record.tick, record.actorCycle,
               kTraceActorName_(record.actorPid),
               kTraceOpName_((RK_TRACE_OP)record.op),
               record.result, record.value);
    }
}

#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
/* Snapshot and print the selected task's retained effective-priority
 * changes. */
static VOID kTracePrintTaskPrioHist_(CHAR const *taskNamePtr)
{
    RK_TRACE_PRIO_RECORD_INFO records[RK_CONF_TRACE_RECORD_DEPTH];
    RK_TCB const *taskPtr = NULL;
    UINT count = 0U;
    CHAR name[RK_OBJ_MAX_NAME_LEN];

    name[0] = '\0';
    RK_CR_AREA
    RK_CR_ENTER
    taskPtr = kTraceFindTaskByNameOrPid_(taskNamePtr);
    if (taskPtr != NULL)
    {
        RK_TID const tid = taskPtr->tid;
        kTraceNameCopy_(name, taskPtr->taskName);
        UINT const toCopy = tracePrioRecordCount[tid];
        UINT start = 0U;
        if (tracePrioRecordCount[tid] == RK_CONF_TRACE_RECORD_DEPTH)
        {
            start = tracePrioRecordHead[tid];
        }
        for (UINT i = 0U; i < toCopy; i++)
        {
            UINT const idx = (start + i) % RK_CONF_TRACE_RECORD_DEPTH;
            records[i] = tracePrioRecords[tid][idx];
        }
        count = toCopy;
    }
    RK_CR_EXIT

    if (taskPtr == NULL)
    {
        kTracePrintf_("\r\nktrace: task '%s' not found\r\n", taskNamePtr);
        return;
    }

    kTracePrintf_("\r\nhistory task/%s\r\n", name);
    kTracePrintf_("TICK     CYCLE    ACTOR    REASON   OLD NEW NOM\r\n");

    for (UINT i = 0U; i < count; i++)
    {
        RK_TRACE_PRIO_RECORD_INFO const *const recordPtr = &records[i];
        kTracePrintf_("%8lu %8lu %-8s %-8s %3u %3u %3u\r\n",
               recordPtr->tick, recordPtr->actorCycle,
               kTraceActorName_(recordPtr->actorPid), "prio",
               recordPtr->oldPriority, recordPtr->newPriority,
               recordPtr->nominalPriority);
    }
}
#else
/* Report that the build has task priority history disabled. */
static VOID kTracePrintTaskPrioHist_(CHAR const *taskNamePtr)
{
    K_UNUSE(taskNamePtr);
    kTracePrintf_("\r\nktrace: task priority history disabled\r\n");
}
#endif

/* Route a history request to one object, one task, or all registered
 * objects. */
static VOID kTracePrintHist_(CHAR const *namePtr)
{
    namePtr = kTraceSkipSpaces_(namePtr);
    if ((namePtr != NULL) && (namePtr[0] != '\0'))
    {
        RK_TRACE_OBJECT_SLOT const *slotPtr = NULL;
        if (kTraceStrStarts_(namePtr, "task/") == RK_TRUE)
        {
            kTracePrintTaskPrioHist_(namePtr + 5);
            return;
        }
        RK_CR_AREA
        RK_CR_ENTER
        slotPtr = kTraceFindSlotByName_(namePtr);
        RK_CR_EXIT
        if (slotPtr == NULL)
        {
            kTracePrintf_("\r\nktrace: object '%s' not found\r\n", namePtr);
            return;
        }
        kTracePrintHistSlot_(slotPtr);
        return;
    }

    for (UINT i = 0U; i < RK_CONF_TRACE_MAX_OBJECTS; i++)
    {
        RK_TRACE_OBJECT_SLOT const *slotPtr = NULL;
        RK_CR_AREA
        RK_CR_ENTER
        if (i < traceObjectCount)
        {
            slotPtr = &traceObjects[i];
        }
        RK_CR_EXIT
        if (slotPtr != NULL)
        {
            kTracePrintHistSlot_(slotPtr);
        }
    }
}

/* Emit a delimited capture containing frames, task state, and retained
 * histories. */
static VOID kTracePrintCapture_(VOID)
{
    kTracePrintf_("\r\nKTRACE_CAPTURE_BEGIN\r\n");
#if (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U)
    kTraceOverflowDrain_();
    kTraceFrameBufferPrint_(RK_FALSE);
#else
    kTracePrintf_("\r\nktrace: frame buffer disabled\r\n");
#endif
    kTracePrintTop_();
    kTracePrintHist_(NULL);
#if (RK_CONF_TRACE_TASK_PRIO_HISTORY == ON)
    for (UINT tid = 0U; tid < RK_NTHREADS; tid++)
    {
        RK_CR_AREA
        RK_CR_ENTER
        RK_BOOL const hasHistory = ((RK_gTcbs[tid].init == RK_TRUE) &&
                                    (tracePrioRecordCount[tid] != 0U));
        RK_CR_EXIT
        if (hasHistory == RK_TRUE)
        {
            CHAR selector[12];
            (void)snprintf(selector, sizeof(selector), "%u", tid);
            kTracePrintTaskPrioHist_(selector);
        }
    }
#endif
    kTracePrintf_("\r\nKTRACE_CAPTURE_END\r\n");
}

/* Parse a console command, run the requested trace report, and print the
 * next prompt. */
static VOID kTraceExec_(CHAR const *linePtr)
{
    linePtr = kTraceSkipSpaces_(linePtr);

    if ((kTraceStrEq_(linePtr, "source") == RK_TRUE) ||
        (kTraceStrStarts_(linePtr, "source ") == RK_TRUE))
    {
        kTracePrintf_("\r\nktrace> ");
        return;
    }

    if (kTraceStrEq_(linePtr, "top") == RK_TRUE)
    {
        kTracePrintTop_();
    }
    else if (kTraceStrEq_(linePtr, "list kobjects") == RK_TRUE)
    {
        kTracePrintKobjects_();
    }
#if (RK_TRACE_HAS_MESG_OBJECTS == ON)
    else if (kTraceStrEq_(linePtr, "list kmesg") == RK_TRUE)
    {
        kTracePrintKmesg_();
    }
#endif
#if (RK_TRACE_HAS_IPC == ON)
    else if (kTraceStrEq_(linePtr, "list kipc") == RK_TRUE)
    {
        kTracePrintKipc_();
    }
#endif
#if ((RK_CONF_SEMAPHORE == ON) || (RK_CONF_MUTEX == ON))
    else if (kTraceStrEq_(linePtr, "list ksema") == RK_TRUE)
    {
        kTracePrintKsema_();
    }
#endif
    else if (kTraceStrEq_(linePtr, "list kmem") == RK_TRUE)
    {
        kTracePrintKmem_();
    }
#if (RK_CONF_SLEEP_QUEUE == ON)
    else if (kTraceStrEq_(linePtr, "list ksleepq") == RK_TRUE)
    {
        kTracePrintKsleepq_();
    }
#endif
#if (RK_CONF_MRM == ON)
    else if (kTraceStrEq_(linePtr, "list kmrm") == RK_TRUE)
    {
        kTracePrintKmrm_();
    }
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
    else if (kTraceStrEq_(linePtr, "list ktimers") == RK_TRUE)
    {
        kTracePrintKtimers_();
    }
    else if (kTraceStrEq_(linePtr, "list ktimerq") == RK_TRUE)
    {
        kTracePrintKtimerq_();
    }
#endif
    else if (kTraceStrStarts_(linePtr, "history") == RK_TRUE)
    {
        kTracePrintHist_(linePtr + 7);
    }
    else if (kTraceStrStarts_(linePtr, "hist") == RK_TRUE)
    {
        kTracePrintHist_(linePtr + 4);
    }
    else if ((kTraceStrEq_(linePtr, "dump") == RK_TRUE) ||
             (kTraceStrEq_(linePtr, "dump frames") == RK_TRUE))
    {
#if (RK_CONF_TRACE_FRAME_BUFFER_DEPTH > 0U)
        kTraceFrameBufferPrint_(RK_TRUE);
#else
        kTracePrintf_("\r\nktrace: frame buffer disabled\r\n");
#endif
    }
    else if (kTraceStrEq_(linePtr, "capture") == RK_TRUE)
    {
        kTracePrintCapture_();
    }
    else if ((kTraceStrEq_(linePtr, "help") == RK_TRUE) ||
             (kTraceStrEq_(linePtr, "ktrace") == RK_TRUE) ||
             (kTraceStrEq_(linePtr, "?") == RK_TRUE))
    {
        kTracePrintHelp_();
    }
    else if (linePtr[0] != '\0')
    {
        kTracePrintf_("\r\nktrace: unknown command '%s'\r\n", linePtr);
        kTracePrintHelp_();
    }
    kTracePrintf_("\r\nktrace> ");
}

VOID kTracePoll(VOID)
{
    CHAR ch = '\0';

    while (kTraceUartGetc(&ch) > 0)
    {
        if ((ch == '\r') || (ch == '\n'))
        {
            traceLine[traceLineLen] = '\0';
            traceReplyFramed = traceLineFramed;
            kTraceExec_(traceLine);
            traceReplyFramed = RK_FALSE;
            traceLineFramed = RK_FALSE;
            traceLineLen = 0U;
        }
        else if ((ch == (CHAR)RK_TRACE_CONSOLE_TAG) && (traceLineLen == 0U))
        {
            traceLineFramed = RK_TRUE;
        }
        else if ((ch == '\b') || (ch == 0x7FU))
        {
            if (traceLineLen > 0U)
            {
                traceLineLen--;
            }
        }
        else if ((ch >= ' ') && (ch <= '~'))
        {
            if (traceLineLen < (RK_CONF_TRACE_LINE_LEN - 1U))
            {
                traceLine[traceLineLen] = ch;
                traceLineLen++;
            }
        }
        else
        {
            /* no-op */
        }
    }
}

/* Drains trace overflow records and handles UART console commands in task
 * context. Blocks until UART receive or trace overflow signals more work. */
static VOID kTraceTask_(VOID *args)
{
    RK_UNUSEARGS

    kTracePrintf_("\r\nktrace> ");
    while (1)
    {
        kTraceOverflowDrain_();
        kTracePoll();
        kEventGet((RK_TRACE_RX_EVENT | RK_TRACE_OVERFLOW_EVENT), RK_EVENT_ANY,
                  NULL, RK_WAIT_FOREVER);
    }
}

RK_ERR kTraceInit(VOID)
{
    if (traceTaskHandle != NULL)
    {
        return (RK_ERR_SUCCESS);
    }

    RK_ERR err = kTaskInit(&traceTaskHandle, kTraceTask_, RK_NO_ARGS,
                           "KTrace", traceStack, RK_CONF_TRACE_STACKSIZE,
                           RK_CONF_TRACE_PRIO, RK_PREEMPT);
    if (err == RK_ERR_SUCCESS)
    {
        kTraceUartRxEnable();
    }
    return (err);
}

#endif /* RK_CONF_TRACE */
