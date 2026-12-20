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

#ifndef RK_RINGBUF_H
#define RK_RINGBUF_H

#include <kenv.h>
#include <kcoredefs.h>
#include <kcommondefs.h>
#include <kobjs.h>

#ifdef __cplusplus
extern "C" {
#endif


RK_ERR kFIFOInit(RK_FIFO *const, VOID *const, ULONG const);
RK_BOOL kFIFOIsEmpty(RK_FIFO const *const);
RK_BOOL kFIFOIsFull(RK_FIFO const *const);
ULONG kFIFOWrite(RK_FIFO *const, VOID const *const, ULONG const);
ULONG kFIFORead(RK_FIFO *const, VOID *const, ULONG const);

#ifdef __cplusplus
}
#endif

#endif
