/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V0.94.0  | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* COMPONENT: DYNAMIC KERNEL OBJECT PARTITIONS                                */
/******************************************************************************/

#define RK_SOURCE_CODE

#include <kdynobjs.h>
#include <kerr.h>
#include <kmem.h>
#include <kbroadcastmesg.h>
#include <kmailbox.h>
#include <kmrm.h>
#include <kmutex.h>
#include <ksema.h>
#include <ksleepq.h>
#include <kstring.h>
#include <ktimer.h>
#include <ktrace.h>

#if (RK_CONF_DYNAMIC_OBJECTS == ON)

static RK_BOOL dynObjPartitionsInit;

/* declare the partitions */
#if ((RK_CONF_SEMAPHORE == ON) && (RK_CONF_DYNAMIC_SEMAPHORES_MAX > 0U))
static RK_MEM_PARTITION dynSemaPart;
static ULONG dynSemaPool[RK_CONF_DYNAMIC_SEMAPHORES_MAX]
                         [RK_TYPE_WORD_COUNT(RK_SEMAPHORE)] K_ALIGN(4);
#endif

#if ((RK_CONF_MUTEX == ON) && (RK_CONF_DYNAMIC_MUTEXES_MAX > 0U))
static RK_MEM_PARTITION dynMutexPart;
static ULONG dynMutexPool[RK_CONF_DYNAMIC_MUTEXES_MAX]
                          [RK_TYPE_WORD_COUNT(RK_MUTEX)] K_ALIGN(4);
#endif

#if ((RK_CONF_SLEEP_QUEUE == ON) && (RK_CONF_DYNAMIC_SLEEP_QUEUES_MAX > 0U))
static RK_MEM_PARTITION dynSleepqPart;
static ULONG dynSleepqPool[RK_CONF_DYNAMIC_SLEEP_QUEUES_MAX]
                           [RK_TYPE_WORD_COUNT(RK_SLEEP_QUEUE)] K_ALIGN(4);
#endif

#if ((RK_CONF_MAILBOX == ON) && (RK_CONF_DYNAMIC_MAILBOXES_MAX > 0U))
static RK_MEM_PARTITION dynMailboxPart;
static ULONG dynMailboxPool[RK_CONF_DYNAMIC_MAILBOXES_MAX]
                           [RK_TYPE_WORD_COUNT(RK_MAILBOX)] K_ALIGN(4);
#endif

#if ((RK_CONF_BROADCAST_MESG == ON) && (RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX > 0U))
static RK_MEM_PARTITION dynBroadcastPart;
static ULONG dynBroadcastPool[RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX]
                              [RK_TYPE_WORD_COUNT(RK_BROADCAST_MESG)] K_ALIGN(4);
#endif

#if ((RK_CONF_CALLOUT_TIMER == ON) && (RK_CONF_DYNAMIC_TIMERS_MAX > 0U))
static RK_MEM_PARTITION dynTimerPart;
static ULONG dynTimerPool[RK_CONF_DYNAMIC_TIMERS_MAX]
                          [RK_TYPE_WORD_COUNT(RK_TIMER)] K_ALIGN(4);
#endif


#if ((RK_CONF_MRM == ON) && (RK_CONF_DYNAMIC_MRMS_MAX > 0U))
static RK_MEM_PARTITION dynMrmPart;
static ULONG dynMrmPool[RK_CONF_DYNAMIC_MRMS_MAX]
                        [RK_TYPE_WORD_COUNT(RK_MRM)] K_ALIGN(4);
#endif


/* helpers for checking Ready, Valid/Range, Init, Put, Get */
/* Check that the dynamic-object pools are initialised and the caller is in
 * task context. */
static RK_ERR kDynObjCheckReady_(VOID)
{
    if (dynObjPartitionsInit != RK_TRUE)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
#endif
        return (RK_ERR_OBJ_NOT_INIT);
    }

    if (kIsISR())
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    return (RK_ERR_SUCCESS);
}

/* Check whether a memory partition is initialised and has the expected
 * object type. */
static RK_BOOL kDynObjPartValid_(RK_MEM_PARTITION const *const partPtr)
{
    return (((partPtr != NULL) &&
             (partPtr->objID == RK_MEMALLOC_KOBJ_ID) &&
             (partPtr->init == RK_TRUE))
                ? RK_TRUE
                : RK_FALSE);
}

/* Check a block's pool membership, alignment, and minimum size before
 * recycling the object. */
static RK_BOOL kDynObjPartOwnsBlock_(RK_MEM_PARTITION const *const partPtr,
                                     VOID const *const blockPtr,
                                     ULONG const minSize)
{
    if ((kDynObjPartValid_(partPtr) == RK_FALSE) || (blockPtr == NULL) ||
        (partPtr->blkSize < minSize))
    {
        return (RK_FALSE);
    }

    BYTE const *const poolStartPtr = partPtr->poolPtr;
    BYTE const *const poolEndPtr =
        poolStartPtr + (partPtr->blkSize * partPtr->nMaxBlocks);
    BYTE const *const blockBytePtr = (BYTE const *)blockPtr;
    if ((blockBytePtr < poolStartPtr) || (blockBytePtr >= poolEndPtr))
    {
        return (RK_FALSE);
    }

    ULONG const diff = (ULONG)(blockBytePtr - poolStartPtr);
    return (((diff % partPtr->blkSize) == 0UL) ? RK_TRUE : RK_FALSE);
}

/* initialise a dynamic-object partition once and register its trace name. */
static RK_ERR kDynObjInitPart_(RK_MEM_PARTITION *const partPtr,
                               VOID *const poolPtr,
                               ULONG const objSize,
                               ULONG const maxObjects,
                               CHAR const *const namePtr)
{
    if (partPtr->init == RK_TRUE)
    {
        return (RK_ERR_SUCCESS);
    }

    RK_ERR err = kMemPartitionInit(partPtr, poolPtr, objSize, maxObjects);
    if (err == RK_ERR_SUCCESS)
    {
        kTraceNameObject(partPtr, namePtr);
    }
    return (err);
}

/* Clear an object's state before returning its block to the partition. */
static RK_ERR kDynObjReleaseBlock_(RK_MEM_PARTITION *const partPtr,
                                   VOID *const objPtr,
                                   ULONG const objSize)
{
    RK_MEMSET(objPtr, 0, objSize);

    return (kMemPartitionFree(partPtr, objPtr));
}

/* Report the fault for a dynamic-object operation attempted in an invalid
 * state. */
static RK_ERR kDynObjInvalidState_(VOID)
{
#if (RK_CONF_ERR_CHECK == ON)
    K_ERR_HANDLER(RK_FAULT_TASK_INVALID_STATE);
#endif
    return (RK_ERR_TASK_INVALID_ST);
}

/* Report a dynamic-object block that cannot be released through the
 * expected pool. */
static RK_ERR kDynObjBadPoolBlock_(VOID)
{
#if (RK_CONF_ERR_CHECK == ON)
    K_ERR_HANDLER(RK_FAULT_MEM_FREE);
#endif
    return (RK_ERR_MEM_FREE);
}

/* init all partitions that must be init */
RK_ERR kObjPartitionsInit(VOID)
{
    if (kIsISR())
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_ISR_PRIMITIVE);
#endif
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
    }

    RK_ERR err = RK_ERR_SUCCESS;

#if ((RK_CONF_MAILBOX == ON) && (RK_CONF_DYNAMIC_MAILBOXES_MAX > 0U))
    err = kDynObjInitPart_(&dynMailboxPart, dynMailboxPool,
                          sizeof(RK_MAILBOX),
                          RK_CONF_DYNAMIC_MAILBOXES_MAX, "DynMbox");
    if (err != RK_ERR_SUCCESS)
        return (err);
#endif

#if ((RK_CONF_BROADCAST_MESG == ON) && (RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX > 0U))
    err = kDynObjInitPart_(&dynBroadcastPart, dynBroadcastPool,
                           sizeof(RK_BROADCAST_MESG),
                           RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX, "DynBcast");
    if (err != RK_ERR_SUCCESS)
        return (err);
#endif

#if ((RK_CONF_SEMAPHORE == ON) && (RK_CONF_DYNAMIC_SEMAPHORES_MAX > 0U))
    err = kDynObjInitPart_(&dynSemaPart, dynSemaPool, sizeof(RK_SEMAPHORE),
                           RK_CONF_DYNAMIC_SEMAPHORES_MAX, "DynSem");
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }
#endif

#if ((RK_CONF_MUTEX == ON) && (RK_CONF_DYNAMIC_MUTEXES_MAX > 0U))
    err = kDynObjInitPart_(&dynMutexPart, dynMutexPool, sizeof(RK_MUTEX),
                           RK_CONF_DYNAMIC_MUTEXES_MAX, "DynMut");
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }
#endif

#if ((RK_CONF_SLEEP_QUEUE == ON) && (RK_CONF_DYNAMIC_SLEEP_QUEUES_MAX > 0U))
    err = kDynObjInitPart_(&dynSleepqPart, dynSleepqPool,
                           sizeof(RK_SLEEP_QUEUE),
                           RK_CONF_DYNAMIC_SLEEP_QUEUES_MAX, "DynSlp");
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }
#endif


#if ((RK_CONF_CALLOUT_TIMER == ON) && (RK_CONF_DYNAMIC_TIMERS_MAX > 0U))
    err = kDynObjInitPart_(&dynTimerPart, dynTimerPool, sizeof(RK_TIMER),
                           RK_CONF_DYNAMIC_TIMERS_MAX, "DynTmr");
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }
#endif


#if ((RK_CONF_MRM == ON) && (RK_CONF_DYNAMIC_MRMS_MAX > 0U))
    err = kDynObjInitPart_(&dynMrmPart, dynMrmPool, sizeof(RK_MRM),
                           RK_CONF_DYNAMIC_MRMS_MAX, "DynMRM");
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }
#endif

    dynObjPartitionsInit = RK_TRUE;
    return (RK_ERR_SUCCESS);
}

/* create/destroy methods per object */
/* note _HANDLE is already a pointer */

#if (RK_CONF_SEMAPHORE == ON)
RK_ERR kSemaphoreCreate(RK_SEMAPHORE_HANDLE *const semaHandlePtr,
                        UINT const initValue, UINT const maxValue,
                        RK_OPTION const waitOrder)
{
    if (semaHandlePtr == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }
    *semaHandlePtr = NULL;

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_SEMAPHORES_MAX > 0U)
    RK_SEMAPHORE_HANDLE semaPtr =
        (RK_SEMAPHORE_HANDLE)kMemPartitionAlloc(&dynSemaPart);
    if (semaPtr == NULL)
    {
        return (RK_ERR_MEM_EMPTY);
    }

    RK_MEMSET(semaPtr, 0, sizeof(RK_SEMAPHORE));
    err = kSemaphoreInit(semaPtr, initValue, maxValue, waitOrder);
    if (err != RK_ERR_SUCCESS)
    {
        RK_MEMSET(semaPtr, 0, sizeof(RK_SEMAPHORE));
        kMemPartitionFree(&dynSemaPart, semaPtr);
        return (err);
    }

    *semaHandlePtr = semaPtr;
    return (RK_ERR_SUCCESS);
#else
    (void)initValue;
    (void)maxValue;
    (void)waitOrder;
    return (RK_ERR_MEM_EMPTY);
#endif
}

RK_ERR kSemaphoreDestroy(RK_SEMAPHORE_HANDLE *const semaHandlePtr)
{
    if ((semaHandlePtr == NULL) || (*semaHandlePtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_SEMAPHORES_MAX > 0U)
    RK_CR_AREA
    RK_CR_ENTER

    RK_SEMAPHORE_HANDLE const semaPtr = *semaHandlePtr;
    if (kDynObjPartOwnsBlock_(&dynSemaPart, semaPtr,
                              sizeof(RK_SEMAPHORE)) == RK_FALSE)
    {
        RK_CR_EXIT
        return (kDynObjBadPoolBlock_());
    }

    if ((semaPtr->objID != RK_SEMAPHORE_KOBJ_ID) ||
        (semaPtr->init != RK_TRUE))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (semaPtr->waitingQueue.size > 0UL)
    {
        RK_CR_EXIT
        return (kDynObjInvalidState_());
    }

    kTraceRecordObject(semaPtr, RK_TRACE_OP_FREE, RK_ERR_SUCCESS,
                       semaPtr->value);
    kTraceUnregisterObject(semaPtr);
    err = kDynObjReleaseBlock_(&dynSemaPart, semaPtr,
                               sizeof(RK_SEMAPHORE));
    if (err == RK_ERR_SUCCESS)
    {
        *semaHandlePtr = NULL;
    }
    RK_CR_EXIT
    return (err);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}
#endif

#if (RK_CONF_MUTEX == ON)
RK_ERR kMutexCreate(RK_MUTEX_HANDLE *const mutexHandlePtr,
                    UINT const protocol,
                    RK_PRIO const ceilingPrio)
{
    if (mutexHandlePtr == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }
    *mutexHandlePtr = NULL;

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_MUTEXES_MAX > 0U)
    RK_MUTEX_HANDLE mutexPtr =
        (RK_MUTEX_HANDLE)kMemPartitionAlloc(&dynMutexPart);
    if (mutexPtr == NULL)
    {
        return (RK_ERR_MEM_EMPTY);
    }

    RK_MEMSET(mutexPtr, 0, sizeof(RK_MUTEX));
    err = kMutexInit(mutexPtr, protocol, ceilingPrio);
    if (err != RK_ERR_SUCCESS)
    {
        RK_MEMSET(mutexPtr, 0, sizeof(RK_MUTEX));
        kMemPartitionFree(&dynMutexPart, mutexPtr);
        return (err);
    }

    *mutexHandlePtr = mutexPtr;
    return (RK_ERR_SUCCESS);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}

RK_ERR kMutexDestroy(RK_MUTEX_HANDLE *const mutexHandlePtr)
{
    if ((mutexHandlePtr == NULL) || (*mutexHandlePtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_MUTEXES_MAX > 0U)
    RK_CR_AREA
    RK_CR_ENTER

    RK_MUTEX_HANDLE const mutexPtr = *mutexHandlePtr;
    if (kDynObjPartOwnsBlock_(&dynMutexPart, mutexPtr,
                              sizeof(RK_MUTEX)) == RK_FALSE)
    {
        RK_CR_EXIT
        return (kDynObjBadPoolBlock_());
    }

    if ((mutexPtr->objID != RK_MUTEX_KOBJ_ID) ||
        (mutexPtr->init != RK_TRUE))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (mutexPtr->lock != RK_FALSE)
    {
        RK_CR_EXIT
        return (RK_ERR_MUTEX_LOCKED);
    }

    if ((mutexPtr->ownerPtr != NULL) || (mutexPtr->waitingQueue.size > 0UL))
    {
        RK_CR_EXIT
        return (kDynObjInvalidState_());
    }

    kTraceRecordObject(mutexPtr, RK_TRACE_OP_FREE, RK_ERR_SUCCESS, 0UL);
    kTraceUnregisterObject(mutexPtr);
    err = kDynObjReleaseBlock_(&dynMutexPart, mutexPtr,
                               sizeof(RK_MUTEX));
    if (err == RK_ERR_SUCCESS)
    {
        *mutexHandlePtr = NULL;
    }
    RK_CR_EXIT
    return (err);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}
#endif

#if (RK_CONF_SLEEP_QUEUE == ON)
RK_ERR kSleepQueueCreate(RK_SLEEP_QUEUE_HANDLE *const sleepqHandlePtr,
                         RK_OPTION const waitOrder)
{
    if (sleepqHandlePtr == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }
    *sleepqHandlePtr = NULL;

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_SLEEP_QUEUES_MAX > 0U)
    RK_SLEEP_QUEUE_HANDLE sleepqPtr =
        (RK_SLEEP_QUEUE_HANDLE)kMemPartitionAlloc(&dynSleepqPart);
    if (sleepqPtr == NULL)
    {
        return (RK_ERR_MEM_EMPTY);
    }

    RK_MEMSET(sleepqPtr, 0, sizeof(RK_SLEEP_QUEUE));
    err = kSleepQueueInit(sleepqPtr, waitOrder);
    if (err != RK_ERR_SUCCESS)
    {
        RK_MEMSET(sleepqPtr, 0, sizeof(RK_SLEEP_QUEUE));
        kMemPartitionFree(&dynSleepqPart, sleepqPtr);
        return (err);
    }

    *sleepqHandlePtr = sleepqPtr;
    return (RK_ERR_SUCCESS);
#else
    (void)waitOrder;
    return (RK_ERR_MEM_EMPTY);
#endif
}

RK_ERR kSleepQueueDestroy(RK_SLEEP_QUEUE_HANDLE *const sleepqHandlePtr)
{
    if ((sleepqHandlePtr == NULL) || (*sleepqHandlePtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_SLEEP_QUEUES_MAX > 0U)
    RK_CR_AREA
    RK_CR_ENTER

    RK_SLEEP_QUEUE_HANDLE const sleepqPtr = *sleepqHandlePtr;
    if (kDynObjPartOwnsBlock_(&dynSleepqPart, sleepqPtr,
                              sizeof(RK_SLEEP_QUEUE)) == RK_FALSE)
    {
        RK_CR_EXIT
        return (kDynObjBadPoolBlock_());
    }

    if ((sleepqPtr->objID != RK_SLEEPQ_KOBJ_ID) ||
        (sleepqPtr->init != RK_TRUE))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (sleepqPtr->waitingQueue.size > 0UL)
    {
        RK_CR_EXIT
        return (kDynObjInvalidState_());
    }

    kTraceRecordObject(sleepqPtr, RK_TRACE_OP_FREE, RK_ERR_SUCCESS, 0UL);
    kTraceUnregisterObject(sleepqPtr);
    err = kDynObjReleaseBlock_(&dynSleepqPart, sleepqPtr,
                               sizeof(RK_SLEEP_QUEUE));
    if (err == RK_ERR_SUCCESS)
    {
        *sleepqHandlePtr = NULL;
    }
    RK_CR_EXIT
    return (err);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}
#endif


#if (RK_CONF_MAILBOX == ON)
#if (RK_CONF_ERR_CHECK == ON)
RK_BOOL kDynObjOwnsMailbox(RK_MAILBOX const *const kobj)
{
#if (RK_CONF_DYNAMIC_MAILBOXES_MAX > 0U)
    return (kDynObjPartOwnsBlock_(&dynMailboxPart, kobj, sizeof(RK_MAILBOX)));
#else
    K_UNUSE(kobj);
    return (RK_FALSE);
#endif
}
#endif

RK_ERR kMailboxCreate(RK_MAILBOX_HANDLE *const handlePtr,
                      VOID *const bufferPtr, ULONG const mesgWords,
                      RK_TASK_HANDLE const owner)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (handlePtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        return (RK_ERR_OBJ_NULL);
    }
#endif
    *handlePtr = NULL;
#if (RK_CONF_ERR_CHECK == ON)
    RK_ERR const readyErr = kDynObjCheckReady_();
    if (readyErr != RK_ERR_SUCCESS)
        return (readyErr);
#endif
#if (RK_CONF_DYNAMIC_MAILBOXES_MAX > 0U)
    RK_MAILBOX_HANDLE const obj = kMemPartitionAlloc(&dynMailboxPart);
    if (obj == NULL)
        return (RK_ERR_MEM_EMPTY);
    RK_MEMSET(obj, 0, sizeof(*obj));
    RK_ERR const err = kMailboxInit(obj, bufferPtr, mesgWords, owner);
    if (err != RK_ERR_SUCCESS)
    {
        kDynObjReleaseBlock_(&dynMailboxPart, obj, sizeof(*obj));
        return (err);
    }
    *handlePtr = obj;
    return (RK_ERR_SUCCESS);
#else
    K_UNUSE(bufferPtr);
    K_UNUSE(mesgWords);
    K_UNUSE(owner);
    return (RK_ERR_MEM_EMPTY);
#endif
}

RK_ERR kMailboxDestroy(RK_MAILBOX_HANDLE *const handlePtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((handlePtr == NULL) || (*handlePtr == NULL))
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        return (RK_ERR_OBJ_NULL);
    }
    RK_ERR const readyErr = kDynObjCheckReady_();
    if (readyErr != RK_ERR_SUCCESS)
        return (readyErr);
#endif
#if (RK_CONF_DYNAMIC_MAILBOXES_MAX > 0U)
    RK_CR_AREA
    RK_CR_ENTER
    RK_MAILBOX_HANDLE const obj = *handlePtr;
#if (RK_CONF_ERR_CHECK == ON)
    if (kDynObjOwnsMailbox(obj) == RK_FALSE)
    {
        RK_CR_EXIT
        return (kDynObjBadPoolBlock_());
    }
    if ((obj->objID != RK_MAILBOX_KOBJ_ID) || (obj->init != RK_TRUE))
    {
        RK_CR_EXIT
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        return (RK_ERR_INVALID_OBJ);
    }
    if (RK_crState != 0U)
    {
        RK_CR_EXIT
        return (kDynObjInvalidState_());
    }
#endif
    RK_ERR err = kMailboxDetach(obj);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }
    kTraceRecordObject(obj, RK_TRACE_OP_FREE, RK_ERR_SUCCESS, 0UL);
    kTraceUnregisterObject(obj);
    err = kDynObjReleaseBlock_(&dynMailboxPart, obj, sizeof(*obj));
    if (err == RK_ERR_SUCCESS)
        *handlePtr = NULL;
    RK_CR_EXIT
    return (err);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}
#endif /* RK_CONF_MAILBOX */

#if (RK_CONF_BROADCAST_MESG == ON)
RK_ERR kBroadcastMesgCreate(RK_BROADCAST_MESG_HANDLE *const handlePtr,
                            VOID *const bufferPtr, ULONG const mesgWords,
                            RK_PRIO const ceilingPrio)
{
    if (handlePtr == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }
    *handlePtr = NULL;
    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
        return (err);
#if (RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX > 0U)
    RK_BROADCAST_MESG_HANDLE const obj = kMemPartitionAlloc(&dynBroadcastPart);
    if (obj == NULL)
        return (RK_ERR_MEM_EMPTY);
    RK_MEMSET(obj, 0, sizeof(*obj));
    err = kBroadcastMesgInitCeiling(obj, bufferPtr, mesgWords, ceilingPrio);
    if (err != RK_ERR_SUCCESS)
    {
        kDynObjReleaseBlock_(&dynBroadcastPart, obj, sizeof(*obj));
        return (err);
    }
    *handlePtr = obj;
    return (RK_ERR_SUCCESS);
#else
    (void)bufferPtr;
    (void)mesgWords;
    (void)ceilingPrio;
    return (RK_ERR_MEM_EMPTY);
#endif
}

RK_ERR kBroadcastMesgDestroy(RK_BROADCAST_MESG_HANDLE *const handlePtr)
{
    if ((handlePtr == NULL) || (*handlePtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }
    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
        return (err);
#if (RK_CONF_DYNAMIC_BROADCAST_MESGS_MAX > 0U)
    RK_CR_AREA
    RK_CR_ENTER
    RK_BROADCAST_MESG_HANDLE const obj = *handlePtr;
    if (kDynObjPartOwnsBlock_(&dynBroadcastPart, obj, sizeof(*obj)) == RK_FALSE)
    {
        RK_CR_EXIT
        return (kDynObjBadPoolBlock_());
    }
    if ((obj->objID != RK_BROADCAST_MESG_KOBJ_ID) || (obj->init != RK_TRUE))
    {
        RK_CR_EXIT
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        return (RK_ERR_INVALID_OBJ);
    }
    if ((obj->waitingReceivers.size != 0UL) || (obj->waitingSenders.size != 0UL) ||
        (obj->activeReceivers != 0UL) || (obj->joinedTasks != 0U) ||
        (obj->waitCalls != 0U))
    {
        RK_CR_EXIT
        return (kDynObjInvalidState_());
    }
    kTraceRecordObject(obj, RK_TRACE_OP_FREE, RK_ERR_SUCCESS, 0UL);
    kTraceUnregisterObject(obj);
    err = kDynObjReleaseBlock_(&dynBroadcastPart, obj, sizeof(*obj));
    if (err == RK_ERR_SUCCESS)
        *handlePtr = NULL;
    RK_CR_EXIT
    return (err);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}
#endif


/* timers are specially useful to be dynamic if using one-shot */

#if (RK_CONF_CALLOUT_TIMER == ON)
RK_ERR kTimerCreate(RK_TIMER_HANDLE *const timerHandlePtr,
                    RK_TICK const phase,
                    RK_TICK const countTicks,
                    RK_TIMER_CALLOUT const funPtr,
                    VOID *const argsPtr,
                    RK_OPTION const reload)
{
    if (timerHandlePtr == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }
    *timerHandlePtr = NULL;

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_TIMERS_MAX > 0U)
    RK_TIMER_HANDLE timerPtr =
        (RK_TIMER_HANDLE)kMemPartitionAlloc(&dynTimerPart);
    if (timerPtr == NULL)
    {
        return (RK_ERR_MEM_EMPTY);
    }

    RK_MEMSET(timerPtr, 0, sizeof(RK_TIMER));
    err = kTimerInit(timerPtr, phase, countTicks, funPtr, argsPtr, reload);
    if (err != RK_ERR_SUCCESS)
    {
        RK_MEMSET(timerPtr, 0, sizeof(RK_TIMER));
        kMemPartitionFree(&dynTimerPart, timerPtr);
        return (err);
    }

    *timerHandlePtr = timerPtr;
    return (RK_ERR_SUCCESS);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}

RK_ERR kTimerDestroy(RK_TIMER_HANDLE *const timerHandlePtr)
{
    if ((timerHandlePtr == NULL) || (*timerHandlePtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_TIMERS_MAX > 0U)
    RK_CR_AREA
    RK_CR_ENTER

    RK_TIMER_HANDLE const timerPtr = *timerHandlePtr;
    if (kDynObjPartOwnsBlock_(&dynTimerPart, timerPtr,
                              sizeof(RK_TIMER)) == RK_FALSE)
    {
        RK_CR_EXIT
        return (kDynObjBadPoolBlock_());
    }

    if ((timerPtr->objID != RK_TIMER_KOBJ_ID) || (timerPtr->init != RK_TRUE))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    err = kTimerCancel(timerPtr);
    if (err != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (err);
    }

    kTraceRecordObject(timerPtr, RK_TRACE_OP_FREE, RK_ERR_SUCCESS, 0UL);
    kTraceUnregisterObject(timerPtr);
    err = kDynObjReleaseBlock_(&dynTimerPart, timerPtr,
                               sizeof(RK_TIMER));
    if (err == RK_ERR_SUCCESS)
    {
        *timerHandlePtr = NULL;
    }
    RK_CR_EXIT
    return (err);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}
#endif

#if (RK_CONF_MRM == ON)
RK_ERR kMRMCreate(RK_MRM_HANDLE *const mrmHandlePtr,
                  RK_MRM_BUF *const mrmPoolPtr,
                  VOID *mesgPoolPtr,
                  ULONG const nBufs,
                  ULONG const dataSizeWords)
{
    if (mrmHandlePtr == NULL)
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }
    *mrmHandlePtr = NULL;

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_MRMS_MAX > 0U)
    RK_MRM_HANDLE mrmPtr = (RK_MRM_HANDLE)kMemPartitionAlloc(&dynMrmPart);
    if (mrmPtr == NULL)
    {
        return (RK_ERR_MEM_EMPTY);
    }

    RK_MEMSET(mrmPtr, 0, sizeof(RK_MRM));
    err = kMRMInit(mrmPtr, mrmPoolPtr, mesgPoolPtr, nBufs, dataSizeWords);
    if (err != RK_ERR_SUCCESS)
    {
        RK_MEMSET(mrmPtr, 0, sizeof(RK_MRM));
        kMemPartitionFree(&dynMrmPart, mrmPtr);
        return (err);
    }

    *mrmHandlePtr = mrmPtr;
    return (RK_ERR_SUCCESS);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}

RK_ERR kMRMDestroy(RK_MRM_HANDLE *const mrmHandlePtr)
{
    if ((mrmHandlePtr == NULL) || (*mrmHandlePtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        return (RK_ERR_OBJ_NULL);
    }

    RK_ERR err = kDynObjCheckReady_();
    if (err != RK_ERR_SUCCESS)
    {
        return (err);
    }

#if (RK_CONF_DYNAMIC_MRMS_MAX > 0U)
    RK_CR_AREA
    RK_CR_ENTER

    RK_MRM_HANDLE const mrmPtr = *mrmHandlePtr;
    if (kDynObjPartOwnsBlock_(&dynMrmPart, mrmPtr,
                              sizeof(RK_MRM)) == RK_FALSE)
    {
        RK_CR_EXIT
        return (kDynObjBadPoolBlock_());
    }

    if ((mrmPtr->objID != RK_MRM_KOBJ_ID) || (mrmPtr->init != RK_TRUE))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

#if (RK_CONF_ERR_CHECK == ON)
    if (mrmPtr->publisherHandle != kTaskGetRunningHandle())
    {
        RK_CR_EXIT
        K_ERR_HANDLER(RK_FAULT_INVALID_OWNER);
        return (RK_ERR_INVALID_OWNER);
    }
#endif

    ULONG const currentHeld = (mrmPtr->currBufPtr != NULL) ? 1UL : 0UL;
    if (((mrmPtr->currBufPtr != NULL) &&
         ((mrmPtr->currBufPtr->nUsers > 0UL) ||
          (mrmPtr->currBufPtr->reserved == RK_TRUE))) ||
        ((mrmPtr->mrmMem.nMaxBlocks - mrmPtr->mrmMem.nFreeBlocks) !=
         currentHeld) ||
        ((mrmPtr->mrmDataMem.nMaxBlocks - mrmPtr->mrmDataMem.nFreeBlocks) !=
         currentHeld))
    {
        RK_CR_EXIT
        return (kDynObjInvalidState_());
    }

    if (mrmPtr->currBufPtr != NULL)
    {
        VOID *const dataPtr = mrmPtr->currBufPtr->mrmData;
        err = kMemPartitionFree(&mrmPtr->mrmDataMem, dataPtr);
        if (err != RK_ERR_SUCCESS)
        {
            RK_CR_EXIT
            return (err);
        }
        err = kMemPartitionFree(&mrmPtr->mrmMem, mrmPtr->currBufPtr);
        if (err != RK_ERR_SUCCESS)
        {
            RK_CR_EXIT
            return (err);
        }
        mrmPtr->currBufPtr = NULL;
    }

    kTraceUnregisterObject(&mrmPtr->mrmDataMem);
    kTraceUnregisterObject(&mrmPtr->mrmMem);
    kTraceRecordObject(mrmPtr, RK_TRACE_OP_FREE, RK_ERR_SUCCESS, 0UL);
    kTraceUnregisterObject(mrmPtr);
    err = kDynObjReleaseBlock_(&dynMrmPart, mrmPtr,
                               sizeof(RK_MRM));
    if (err == RK_ERR_SUCCESS)
    {
        *mrmHandlePtr = NULL;
    }
    RK_CR_EXIT
    return (err);
#else
    return (RK_ERR_MEM_EMPTY);
#endif
}
#endif

#endif /* RK_CONF_DYNAMIC_OBJECTS */
