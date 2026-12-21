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

RK_ERR kFIFOInit(RK_FIFO *const fifoPtr, VOID *const bufPtr,
                 ULONG const capacity)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((fifoPtr == NULL) || (bufPtr == NULL) || (capacity == 0UL) ||
        !RK_IS_WORD_ALIGNED((UINTPTR)bufPtr))
    {
        return (RK_ERR_INVALID_PARAM);
    }
#endif

    fifoPtr->bufPtr = (BYTE *)bufPtr;
    fifoPtr->capacity = capacity;
    fifoPtr->used = 0UL;
    fifoPtr->writePos = 0UL;
    fifoPtr->readPos = 0UL;
    return (RK_ERR_SUCCESS);
}

RK_BOOL kFIFOIsEmpty(RK_FIFO const *const fifoPtr)
{
    return ((RK_BOOL)(fifoPtr->used == 0UL));
}

RK_BOOL kFIFOIsFull(RK_FIFO const *const fifoPtr)
{
    return ((RK_BOOL)(fifoPtr->used == fifoPtr->capacity));
}

ULONG kFIFOWrite(RK_FIFO *const fifoPtr, VOID const *const srcBufPtr,
                 ULONG const bytes)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((fifoPtr == NULL) || (srcBufPtr == NULL))
    {
        return (0UL);
    }
#endif

    ULONG const space = fifoPtr->capacity - fifoPtr->used;
    ULONG const count = (bytes < space) ? bytes : space;
    if (count == 0UL)
    {
        return (0UL);
    }

    BYTE const *const srcPtr = (BYTE const *)srcBufPtr;
    ULONG const tail = fifoPtr->capacity - fifoPtr->writePos;
    ULONG const first = (count < tail) ? count : tail;
    RK_MEMCPY(fifoPtr->bufPtr + fifoPtr->writePos, srcPtr, first);
    if (count > first)
    {
        RK_MEMCPY(fifoPtr->bufPtr, srcPtr + first, count - first);
    }

    fifoPtr->writePos = (count >= tail) ? count - tail : fifoPtr->writePos + count;
    fifoPtr->used += count;
    return (count);
}

ULONG kFIFORead(RK_FIFO *const fifoPtr, VOID *const dstBufPtr,
                ULONG const bytes)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((fifoPtr == NULL) || (dstBufPtr == NULL))
    {
        return (0UL);
    }
#endif

    ULONG const count = (bytes < fifoPtr->used) ? bytes : fifoPtr->used;
    if (count == 0UL)
    {
        return (0UL);
    }

    BYTE *const dstPtr = (BYTE *)dstBufPtr;
    ULONG const tail = fifoPtr->capacity - fifoPtr->readPos;
    ULONG const first = (count < tail) ? count : tail;
    RK_MEMCPY(dstPtr, fifoPtr->bufPtr + fifoPtr->readPos, first);
    if (count > first)
    {
        RK_MEMCPY(dstPtr + first, fifoPtr->bufPtr, count - first);
    }

    fifoPtr->readPos = (count >= tail) ? count - tail : fifoPtr->readPos + count;
    fifoPtr->used -= count;
    return (count);
}
