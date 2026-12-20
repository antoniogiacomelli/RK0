/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RK_WATCHDOG_H
#define RK_WATCHDOG_H

#include <kdevice.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    ULONG timeoutMs;
} RK_WATCHDOG_CONFIG;

typedef struct
{
    ULONG timeoutMs;
    ULONG actualTimeoutMs;
    RK_BOOL watchdogReset;
    RK_BOOL running;
    RK_BOOL starting;
    RK_ERR startResult;
} RK_WATCHDOG_STATUS;

typedef struct
{
    /* Open, refresh and close run with interrupts masked. */
    /* Prepare a timeout without starting the watchdog. */
    RK_ERR (*open)(VOID *context, RK_WATCHDOG_CONFIG const *config,
                   ULONG *actualMs, RK_BOOL *watchdogReset);
    /* Start runs in task context with no driver-held interrupt mask.
     * Report whether hardware was armed, even if configuration fails. */
    RK_ERR (*start)(VOID *context, RK_BOOL *running);
    VOID (*refresh)(VOID *context);
    VOID (*close)(VOID *context);
} RK_WATCHDOG_PORT_OPS;

typedef struct
{
    RK_DEVICE device;
    RK_WATCHDOG_PORT_OPS const *port;
    VOID *context;
    RK_WATCHDOG_STATUS status;
    RK_BOOL opened;
} RK_WATCHDOG;

RK_ERR kWatchdogInit(RK_WATCHDOG *watchdog,
                     RK_WATCHDOG_PORT_OPS const *port, VOID *context);

#ifdef __cplusplus
}
#endif
#endif
