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

/******************************************************************************/
#ifndef RK_MEM_H
#define RK_MEM_H
#include <kenv.h>
#include <kcoredefs.h>
#include <kcommondefs.h>
#include <kobjs.h>
#include <kstring.h>
#ifdef __cplusplus
extern "C" {
#endif

RK_ERR kMemPartitionInit(RK_MEM_PARTITION* const, VOID*, ULONG const, ULONG);
VOID* kMemPartitionAlloc(RK_MEM_PARTITION* const);
RK_ERR kMemPartitionFree(RK_MEM_PARTITION* const, VOID*);
RK_ERR kMemPartitionQuery(RK_MEM_PARTITION const *const, RK_QUERY_INFO *const);

/* Read a link from a word-aligned free block through its representation. */
RK_FORCE_INLINE
static inline BYTE *kMemPartitionNext_(BYTE const *const blockPtr)
{
    BYTE *nextPtr;
    RK_MEMCPY(&nextPtr, __builtin_assume_aligned(blockPtr, RK_WORD_SIZE),
              sizeof(nextPtr));
    return (nextPtr);
}

#if (RK_CONF_ERR_CHECK == ON)

/* The caller holds the critical section throughout the bounded search. */
RK_FORCE_INLINE
static inline RK_BOOL kMemPartitionFreeListContains_(
    RK_MEM_PARTITION const *const kobj, VOID const *const blockPtr)
{
    BYTE *freeBlockPtr = kobj->freeListPtr;

    for (ULONG i = 0UL; (i < kobj->nFreeBlocks) && (freeBlockPtr != NULL);
         i++)
    {
        if ((VOID const *)freeBlockPtr == blockPtr)
        {
            return (RK_TRUE);
        }

        freeBlockPtr = kMemPartitionNext_(freeBlockPtr);
    }

    return (RK_FALSE);
}
#endif

/* On ARM a foreign pointer can be checked by address. An address below the
 * pool gives an unsigned offset outside the validated partition extent. */
RK_FORCE_INLINE
static inline RK_BOOL kMemPartitionBlockValid_(
    RK_MEM_PARTITION const *const partPtr,
    VOID const *const blockPtr)
{
    UINTPTR const offset = (UINTPTR)blockPtr - (UINTPTR)partPtr->poolPtr;
    return (((offset < partPtr->blkSize * partPtr->nMaxBlocks) &&
             ((offset % partPtr->blkSize) == 0UL)) ? RK_TRUE : RK_FALSE);
}

#ifdef __cplusplus
}
#endif

#endif
