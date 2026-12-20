/* SPDX-License-Identifier: Apache-2.0 */
#include <kwatchdog.h>
#include <kcoredefs.h>
#include <string.h>

static RK_ERR WatchdogOpen_(VOID *context, VOID const *config)
{
    RK_WATCHDOG *const watchdog = context;
    RK_WATCHDOG_CONFIG const *const settings = config;
#if (RK_CONF_ERR_CHECK == ON)
    if ((settings == NULL) || (settings->timeoutMs == 0UL))
        return (RK_ERR_INVALID_PARAM);
#endif
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_DEV_ERR_BUSY;
    if (!watchdog->opened)
    {
        RK_WATCHDOG_STATUS status = {.timeoutMs = settings->timeoutMs};
        err = watchdog->port->open(watchdog->context, settings,
                                   &status.actualTimeoutMs, &status.watchdogReset);
        if (err == RK_ERR_SUCCESS)
        {
            watchdog->status = status;
            watchdog->opened = RK_TRUE;
        }
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR WatchdogClose_(VOID *context)
{
    RK_WATCHDOG *const watchdog = context;
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (watchdog->opened)
    {
        err = RK_DEV_ERR_BUSY;
        if (!watchdog->status.starting && !watchdog->status.running)
        {
            watchdog->port->close(watchdog->context);
            watchdog->opened = RK_FALSE;
            err = RK_ERR_SUCCESS;
        }
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR WatchdogStart_(RK_WATCHDOG *watchdog)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (kIsISR())
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
#endif
    RK_CR_AREA
    RK_CR_ENTER
    if (!watchdog->opened)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }
    if (watchdog->status.starting || watchdog->status.running)
    {
        RK_CR_EXIT
        return (RK_DEV_ERR_BUSY);
    }
    watchdog->status.starting = RK_TRUE;
    RK_CR_EXIT

    /* Hardware oscillator/register synchronization may take time. */
    RK_BOOL running = RK_FALSE;
    RK_ERR const err = watchdog->port->start(watchdog->context, &running);

    RK_CR_ENTER
    watchdog->status.running = running;
    watchdog->status.startResult = err;
    watchdog->status.starting = RK_FALSE;
    RK_CR_EXIT
    return (err);
}

static RK_ERR WatchdogRefresh_(RK_WATCHDOG *watchdog)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (watchdog->opened)
    {
        err = RK_DEV_ERR_NOT_RUNNING;
        if (watchdog->status.starting)
            err = RK_DEV_ERR_BUSY;
        else if (watchdog->status.running)
        {
            watchdog->port->refresh(watchdog->context);
            err = RK_ERR_SUCCESS;
        }
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR WatchdogStatus_(RK_WATCHDOG *watchdog, VOID *buffer)
{
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (watchdog->opened)
    {
        memcpy(buffer, &watchdog->status, sizeof(watchdog->status));
        err = RK_ERR_SUCCESS;
    }
    RK_CR_EXIT
    return (err);
}

static LONG WatchdogRead_(VOID *context, VOID *buffer, ULONG bytes)
{
    if (bytes < sizeof(RK_WATCHDOG_STATUS))
        return (0L);
    RK_ERR const err = WatchdogStatus_(context, buffer);
    return ((err == RK_ERR_SUCCESS) ? (LONG)sizeof(RK_WATCHDOG_STATUS) : (LONG)err);
}

static LONG WatchdogWrite_(VOID *context, VOID const *buffer, ULONG bytes)
{
    (void)buffer;
    RK_ERR const err = WatchdogRefresh_(context);
    return ((err == RK_ERR_SUCCESS) ? (LONG)bytes : (LONG)err);
}

static RK_ERR WatchdogIoctl_(VOID *context, RK_OPTION command, VOID *arg)
{
    switch (command)
    {
        case RK_DEV_IOCTL_START:
            return (WatchdogStart_(context));
        case RK_DEV_IOCTL_REFRESH:
            return (WatchdogRefresh_(context));
        case RK_DEV_IOCTL_GET_STATUS:
#if (RK_CONF_ERR_CHECK == ON)
            if (arg == NULL)
                return (RK_ERR_INVALID_PARAM);
#endif
            return (WatchdogStatus_(context, arg));
        default:
            return (RK_DEV_ERR_UNSUPPORTED);
    }
}

static RK_DEVICE_OPS const WatchdogOps_ = {
    .open = WatchdogOpen_, .close = WatchdogClose_, .read = WatchdogRead_,
    .write = WatchdogWrite_, .ioctl = WatchdogIoctl_
};

RK_ERR kWatchdogInit(RK_WATCHDOG *watchdog,
                     RK_WATCHDOG_PORT_OPS const *port, VOID *context)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((watchdog == NULL) || (port == NULL) || (port->open == NULL) ||
        (port->start == NULL) || (port->refresh == NULL) || (port->close == NULL))
        return (RK_ERR_INVALID_PARAM);
#endif
    *watchdog = (RK_WATCHDOG){
        .device = {&WatchdogOps_, watchdog}, .port = port, .context = context
    };
    return (RK_ERR_SUCCESS);
}
