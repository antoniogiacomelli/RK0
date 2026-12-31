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
    RK_ERR (*open)(VOID *contextPtr, RK_WATCHDOG_CONFIG const *configPtr,
                   ULONG *actualMsPtr, RK_BOOL *watchdogResetPtr);
    /* Start runs in task context with no driver-held interrupt mask.
     * Report whether hardware was armed, even if configuration fails. */
    RK_ERR (*start)(VOID *contextPtr, RK_BOOL *runningPtr);
    VOID (*refresh)(VOID *contextPtr);
    VOID (*close)(VOID *contextPtr);
} RK_WATCHDOG_PORT_OPS;

typedef struct
{
    RK_DEVICE device;
    RK_WATCHDOG_PORT_OPS const *portOpsPtr;
    VOID *contextPtr;
    RK_WATCHDOG_STATUS status;
    RK_BOOL opened;
} RK_WATCHDOG;

/* Open with an RK_WATCHDOG_CONFIG to select the timeout. START arms the
 * hardware. Each non-empty write refreshes it once, regardless of the data.
 * Read an RK_WATCHDOG_STATUS to check whether the hardware is running. */
RK_ERR kWatchdogInit(RK_WATCHDOG *watchdogPtr,
                     RK_WATCHDOG_PORT_OPS const *portOpsPtr, VOID *contextPtr);

#ifdef __cplusplus
}
#endif
#endif
