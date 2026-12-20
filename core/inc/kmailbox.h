/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RK_MAILBOX_H
#define RK_MAILBOX_H

#include <kenv.h>
#include <kcommondefs.h>
#include <kobjs.h>

#ifdef __cplusplus
extern "C" {
#endif

#if (RK_CONF_MAILBOX == ON)
RK_ERR kMailboxInit(RK_MAILBOX *const, VOID *const, ULONG const,
                    RK_TASK_HANDLE const);
RK_ERR kMailboxDeinit(RK_MAILBOX *const);
#if (RK_CONF_DYNAMIC_OBJECTS == ON)
RK_ERR kMailboxCreate(RK_MAILBOX_HANDLE *const, VOID *const, ULONG const,
                      RK_TASK_HANDLE const);
RK_ERR kMailboxDestroy(RK_MAILBOX_HANDLE *const);
#endif
RK_ERR kMailboxSend(RK_MAILBOX *const, VOID const *const, RK_TICK const);
RK_ERR kMailboxRecv(RK_MAILBOX *const, VOID *const, RK_TICK const);
RK_ERR kMailboxOverwrite(RK_MAILBOX *const, VOID const *const);
RK_ERR kMailboxPeek(RK_MAILBOX const *const, VOID *const);
RK_ERR kMailboxQuery(RK_MAILBOX const *const, RK_QUERY_INFO *const);
RK_ERR kMboxInstallSendCbk(RK_MAILBOX *const, RK_MAILBOX_CALLBACK const);
RK_ERR kMboxInstallRecvCbk(RK_MAILBOX *const, RK_MAILBOX_CALLBACK const);

/* Detach an idle mailbox before deinitialising or returning its storage.
 * The caller holds the critical section. */
RK_ERR kMailboxDetach(RK_MAILBOX *const);

#endif

#ifdef __cplusplus
}
#endif
#endif /* RK_MAILBOX_H */
