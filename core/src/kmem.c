/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V1.0.0   | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/
/******************************************************************************/
/* COMPONENT: PARTITION MEMORY ALLOCATOR                                      */
/******************************************************************************/

#define RK_SOURCE_CODE
#include <kmem.h>
#include <ksch.h>
#include <kstring.h>
#include <ktrace.h>

/* A free block retains its declared type. Copy the link's representation
 * and make the partition's alignment guarantee visible to the compiler. */
RK_FORCE_INLINE
static inline VOID kMemPartitionSetNext_(BYTE *const blockPtr,
                                        BYTE *const nextPtr)
{
    RK_MEMCPY(K_ASSUME_ALIGNED(blockPtr, RK_WORD_SIZE), &nextPtr, sizeof(nextPtr));
}

RK_ERR kMemPartitionInit(RK_MEM_PARTITION *const kobj, VOID *memPoolPtr,
                         ULONG blkSize, ULONG const numBlocks)
{
    RK_CR_AREA

    RK_CR_ENTER

    if ((kobj == NULL) || (memPoolPtr == NULL))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
#endif
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj->init == RK_TRUE)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_DOUBLE_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_DOUBLE_INIT);
    }

#endif

    if ((blkSize == 0UL) || (numBlocks == 0UL) ||
        (blkSize > (RK_ULONG_MAX - (RK_WORD_SIZE - 1UL))) ||
        !RK_IS_WORD_ALIGNED((UINTPTR)memPoolPtr))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    /* Round up to a word and check the full extent before writing any links. */
    blkSize = (blkSize + (RK_WORD_SIZE - 1UL)) & ~(RK_WORD_SIZE - 1UL);
    if ((blkSize < sizeof(BYTE *)) || (numBlocks > (RK_ULONG_MAX / blkSize)) ||
        ((UINTPTR)memPoolPtr > (UINTPTR)-1 - (blkSize * numBlocks - 1UL)))
    {
#if (RK_CONF_ERR_CHECK == ON)
        K_ERR_HANDLER(RK_FAULT_INVALID_PARAM);
#endif
        RK_CR_EXIT
        return (RK_ERR_INVALID_PARAM);
    }

    BYTE *blockPtr = memPoolPtr;
    for (ULONG i = 1UL; i < numBlocks; i++)
    {
        BYTE *const nextPtr = blockPtr + blkSize;
        kMemPartitionSetNext_(blockPtr, nextPtr);
        blockPtr = nextPtr;
    }
    kMemPartitionSetNext_(blockPtr, NULL);

    /* init the control block */
    kobj->blkSize = blkSize;
    kobj->nMaxBlocks = numBlocks;
    kobj->nFreeBlocks = numBlocks;
    kobj->freeListPtr = memPoolPtr;
    kobj->poolPtr = memPoolPtr;
    RK_ERR const queueErr = kTCBQInit(&kobj->waitingQueue);
    if (queueErr != RK_ERR_SUCCESS)
    {
        RK_CR_EXIT
        return (queueErr);
    }
#if (RK_CONF_ASYNCH_MESG == ON)
    /*
     * A plain memory partition has no message ceiling. kMesgPoolInit()
     * enables these fields only for asynchronous direct-message pools.
     */
    kobj->mesgPayloadBytes = 0UL;
    kobj->mesgPrioCeiling = RK_MESG_PRIO_CEILING_NONE;
    kobj->mesgPrioCeilingEnabled = RK_FALSE;
#endif
    kobj->init = RK_TRUE;
    kobj->objID = RK_MEMALLOC_KOBJ_ID;
    kobj->objName[0] = '\0';
    kTraceRegisterObject(kobj, RK_MEMALLOC_KOBJ_ID);
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}

VOID *kMemPartitionAlloc(RK_MEM_PARTITION *const kobj)
{

    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (NULL);
    }

    if (kobj->objID != RK_MEMALLOC_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (NULL);
    }

    if (!kobj->init)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (NULL);
    }

#endif

    VOID *allocPtr = NULL;

    if (kobj->nFreeBlocks > 0)
    {
        allocPtr = kobj->freeListPtr;
        RK_COMPILER_BARRIER
        kobj->nFreeBlocks -= 1;
        kobj->freeListPtr = kMemPartitionNext_(allocPtr);
        kTraceRecordObject(kobj, RK_TRACE_OP_ALLOC, RK_ERR_SUCCESS,
                           kobj->nFreeBlocks);
    }
    else
    {
        kTraceRecordObject(kobj, RK_TRACE_OP_ALLOC, RK_ERR_MEM_EMPTY,
                           kobj->nFreeBlocks);
    }
    RK_CR_EXIT
    return (allocPtr);
}

RK_ERR kMemPartitionFree(RK_MEM_PARTITION *const kobj, VOID *blockPtr)
{

    RK_CR_AREA
    RK_CR_ENTER

#if (RK_CONF_ERR_CHECK == ON)

    if (kobj == NULL || blockPtr == NULL)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NULL);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NULL);
    }

    if (kobj->objID != RK_MEMALLOC_KOBJ_ID)
    {
        K_ERR_HANDLER(RK_FAULT_INVALID_OBJ);
        RK_CR_EXIT
        return (RK_ERR_INVALID_OBJ);
    }

    if (!kobj->init)
    {
        K_ERR_HANDLER(RK_FAULT_OBJ_NOT_INIT);
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }

    /* all blocks belonging to this pool are free */
    RK_BOOL allFree = (kobj->nFreeBlocks == kobj->nMaxBlocks);
    if ((kMemPartitionBlockValid_(kobj, blockPtr) == RK_FALSE) || allFree ||
        /* check for double free */
        (kMemPartitionFreeListContains_(kobj, blockPtr) != RK_FALSE))
    {
        K_ERR_HANDLER(RK_FAULT_MEM_FREE);
        RK_CR_EXIT
        return (RK_ERR_MEM_FREE);
    }

#endif

    kMemPartitionSetNext_(blockPtr, kobj->freeListPtr);
    kobj->freeListPtr = blockPtr;
    kobj->nFreeBlocks += 1;
    kTraceRecordObject(kobj, RK_TRACE_OP_FREE, RK_ERR_SUCCESS,
                       kobj->nFreeBlocks);
    RK_CR_EXIT
    return (RK_ERR_SUCCESS);
}
