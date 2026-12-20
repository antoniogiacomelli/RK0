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
/******************************************************************************/
/* COMPONENT: GENERIC RING BUFFER                                             */
/******************************************************************************/

/**
 * @brief Nonblocking FIFO for arbitrary byte streams in application storage.
 */
#define RK_SOURCE_CODE

#include <kringbuf.h>
#include <kstring.h>

RK_ERR kFIFOInit(RK_FIFO *const kobj, VOID *const bufferPtr,
                 ULONG const capacity)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((kobj == NULL) || (bufferPtr == NULL) || (capacity == 0UL) ||
        !RK_IS_WORD_ALIGNED((UINTPTR)bufferPtr))
    {
        return (RK_ERR_INVALID_PARAM);
    }
#endif

    kobj->bufPtr = (BYTE *)bufferPtr;
    kobj->capacity = capacity;
    kobj->used = 0UL;
    kobj->writePos = 0UL;
    kobj->readPos = 0UL;
    return (RK_ERR_SUCCESS);
}

RK_BOOL kFIFOIsEmpty(RK_FIFO const *const kobj)
{
    return ((RK_BOOL)(kobj->used == 0UL));
}

RK_BOOL kFIFOIsFull(RK_FIFO const *const kobj)
{
    return ((RK_BOOL)(kobj->used == kobj->capacity));
}

ULONG kFIFOWrite(RK_FIFO *const kobj, VOID const *const srcPtr,
                 ULONG const bytes)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((kobj == NULL) || (srcPtr == NULL))
    {
        return (0UL);
    }
#endif

    ULONG const space = kobj->capacity - kobj->used;
    ULONG const count = (bytes < space) ? bytes : space;
    if (count == 0UL)
    {
        return (0UL);
    }

    BYTE const *const src = (BYTE const *)srcPtr;
    ULONG const tail = kobj->capacity - kobj->writePos;
    ULONG const first = (count < tail) ? count : tail;
    RK_MEMCPY(kobj->bufPtr + kobj->writePos, src, first);
    if (count > first)
    {
        RK_MEMCPY(kobj->bufPtr, src + first, count - first);
    }

    kobj->writePos = (count >= tail) ? count - tail : kobj->writePos + count;
    kobj->used += count;
    return (count);
}

ULONG kFIFORead(RK_FIFO *const kobj, VOID *const dstPtr,
                ULONG const bytes)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((kobj == NULL) || (dstPtr == NULL))
    {
        return (0UL);
    }
#endif

    ULONG const count = (bytes < kobj->used) ? bytes : kobj->used;
    if (count == 0UL)
    {
        return (0UL);
    }

    BYTE *const dst = (BYTE *)dstPtr;
    ULONG const tail = kobj->capacity - kobj->readPos;
    ULONG const first = (count < tail) ? count : tail;
    RK_MEMCPY(dst, kobj->bufPtr + kobj->readPos, first);
    if (count > first)
    {
        RK_MEMCPY(dst + first, kobj->bufPtr, count - first);
    }

    kobj->readPos = (count >= tail) ? count - tail : kobj->readPos + count;
    kobj->used -= count;
    return (count);
}
