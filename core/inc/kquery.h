/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RK_QUERY_H
#define RK_QUERY_H

#include <kcommondefs.h>
#include <kobjs.h>

#ifdef __cplusplus
extern "C" {
#endif

RK_ERR kQuery(VOID const *const kobjPtr, RK_QUERY_INFO *const infoPtr);

#ifdef __cplusplus
}
#endif
#endif /* RK_QUERY_H */
