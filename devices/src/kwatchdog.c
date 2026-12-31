/* SPDX-License-Identifier: Apache-2.0 */
#include <kwatchdog.h>
#include <kcoredefs.h>
#include <string.h>

#if (RK_CONF_WATCHDOG == ON)
static RK_ERR WatchdogOpen_(VOID *contextPtr, VOID const *configPtr)
{
    RK_WATCHDOG *const watchdogPtr = contextPtr;
    RK_WATCHDOG_CONFIG const *const settingsPtr = configPtr;
#if (RK_CONF_ERR_CHECK == ON)
    if ((settingsPtr == NULL) || (settingsPtr->timeoutMs == 0UL))
        return (RK_ERR_INVALID_PARAM);
#endif
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_DEV_ERR_BUSY;
    if (!watchdogPtr->opened)
    {
        RK_WATCHDOG_STATUS status = {.timeoutMs = settingsPtr->timeoutMs};
        err = watchdogPtr->portOpsPtr->open(watchdogPtr->contextPtr, settingsPtr,
                                   &status.actualTimeoutMs, &status.watchdogReset);
        if (err == RK_ERR_SUCCESS)
        {
            watchdogPtr->status = status;
            watchdogPtr->opened = RK_TRUE;
        }
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR WatchdogClose_(VOID *contextPtr)
{
    RK_WATCHDOG *const watchdogPtr = contextPtr;
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (watchdogPtr->opened)
    {
        err = RK_DEV_ERR_BUSY;
        if (!watchdogPtr->status.starting && !watchdogPtr->status.running)
        {
            watchdogPtr->portOpsPtr->close(watchdogPtr->contextPtr);
            watchdogPtr->opened = RK_FALSE;
            err = RK_ERR_SUCCESS;
        }
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR WatchdogStart_(RK_WATCHDOG *watchdogPtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (kIsISR())
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
#endif
    RK_CR_AREA
    RK_CR_ENTER
    if (!watchdogPtr->opened)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }
    if (watchdogPtr->status.starting || watchdogPtr->status.running)
    {
        RK_CR_EXIT
        return (RK_DEV_ERR_BUSY);
    }
    /* Exclude close, refresh and a second start while the port waits for LSI. */
    watchdogPtr->status.starting = RK_TRUE;
    RK_CR_EXIT

    /* Hardware oscillator/register synchronization may take time. */
    RK_BOOL running = RK_FALSE;
    RK_ERR const err = watchdogPtr->portOpsPtr->start(watchdogPtr->contextPtr, &running);

    RK_CR_ENTER
    /* A configuration error can occur after the hardware has been armed. */
    watchdogPtr->status.running = running;
    watchdogPtr->status.startResult = err;
    watchdogPtr->status.starting = RK_FALSE;
    RK_CR_EXIT
    return (err);
}

static RK_ERR WatchdogRefresh_(RK_WATCHDOG *watchdogPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (watchdogPtr->opened)
    {
        err = RK_DEV_ERR_NOT_RUNNING;
        if (watchdogPtr->status.starting)
            err = RK_DEV_ERR_BUSY;
        else if (watchdogPtr->status.running)
        {
            watchdogPtr->portOpsPtr->refresh(watchdogPtr->contextPtr);
            err = RK_ERR_SUCCESS;
        }
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR WatchdogStatus_(RK_WATCHDOG *watchdogPtr, VOID *bufPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (watchdogPtr->opened)
    {
        memcpy(bufPtr, &watchdogPtr->status, sizeof(watchdogPtr->status));
        err = RK_ERR_SUCCESS;
    }
    RK_CR_EXIT
    return (err);
}

static LONG WatchdogRead_(VOID *contextPtr, VOID *bufPtr, ULONG bytes)
{
    if (bytes < sizeof(RK_WATCHDOG_STATUS))
        return (0L);
    RK_ERR const err = WatchdogStatus_(contextPtr, bufPtr);
    return ((err == RK_ERR_SUCCESS) ? (LONG)sizeof(RK_WATCHDOG_STATUS) : (LONG)err);
}

static LONG WatchdogWrite_(VOID *contextPtr, VOID const *bufPtr, ULONG bytes)
{
    (void)bufPtr;
    RK_ERR const err = WatchdogRefresh_(contextPtr);
    return ((err == RK_ERR_SUCCESS) ? (LONG)bytes : (LONG)err);
}

static RK_ERR WatchdogIoctl_(VOID *contextPtr, RK_OPTION command, VOID *argPtr)
{
    switch (command)
    {
        case RK_DEV_IOCTL_START:
            return (WatchdogStart_(contextPtr));
        case RK_DEV_IOCTL_REFRESH:
            return (WatchdogRefresh_(contextPtr));
        case RK_DEV_IOCTL_GET_STATUS:
#if (RK_CONF_ERR_CHECK == ON)
            if (argPtr == NULL)
                return (RK_ERR_INVALID_PARAM);
#endif
            return (WatchdogStatus_(contextPtr, argPtr));
        default:
            return (RK_DEV_ERR_UNSUPPORTED);
    }
}

static RK_DEVICE_OPS const WatchdogOps_ = {
    .open = WatchdogOpen_, .close = WatchdogClose_, .read = WatchdogRead_,
    .write = WatchdogWrite_, .ioctl = WatchdogIoctl_
};

RK_ERR kWatchdogInit(RK_WATCHDOG *watchdogPtr,
                     RK_WATCHDOG_PORT_OPS const *portOpsPtr, VOID *contextPtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((watchdogPtr == NULL) || (portOpsPtr == NULL) || (portOpsPtr->open == NULL) ||
        (portOpsPtr->start == NULL) || (portOpsPtr->refresh == NULL) || (portOpsPtr->close == NULL))
        return (RK_ERR_INVALID_PARAM);
#endif
    *watchdogPtr = (RK_WATCHDOG){
        .device = {&WatchdogOps_, watchdogPtr}, .portOpsPtr = portOpsPtr, .contextPtr = contextPtr
    };
    return (RK_ERR_SUCCESS);
}
#endif /* RK_CONF_WATCHDOG */
