/* SPDX-License-Identifier: Apache-2.0 */
#include <ktimerdevice.h>
#include <kcoredefs.h>
#include <limits.h>
#include <string.h>

/* Configure a stopped device. The caller holds the critical section. */
static RK_ERR TimerConfigure_(RK_TIMER_DEVICE *timer,
                              RK_TIMER_DEVICE_CONFIG const *config)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((config == NULL) || (config->periodUs == 0UL) ||
        (config->periodic > RK_TRUE))
        return (RK_ERR_INVALID_PARAM);
#endif
    ULONG actual;
    RK_ERR const err = timer->port->configure(timer->context, timer, config, &actual);
    if (err == RK_ERR_SUCCESS)
    {
        timer->status.config = *config;
        timer->status.actualPeriodUs = actual;
    }
    return (err);
}

static RK_ERR TimerOpen_(VOID *context, VOID const *config)
{
    RK_TIMER_DEVICE *const timer = context;
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_DEV_ERR_BUSY;
    if (!timer->opened)
    {
        err = TimerConfigure_(timer, config);
        if (err == RK_ERR_SUCCESS)
        {
            timer->status.pending = 0UL;
            timer->status.running = RK_FALSE;
            timer->opened = RK_TRUE;
        }
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR TimerClose_(VOID *context)
{
    RK_TIMER_DEVICE *const timer = context;
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (timer->opened)
    {
        timer->port->close(timer->context);
        timer->status.running = RK_FALSE;
        timer->opened = RK_FALSE;
        timer->notify = (RK_DEVICE_NOTIFY){0};
        err = RK_ERR_SUCCESS;
    }
    RK_CR_EXIT
    return (err);
}

static LONG TimerRead_(VOID *context, VOID *buffer, ULONG bytes)
{
    RK_TIMER_DEVICE *const timer = context;
    if (bytes < sizeof(ULONG))
        return (0L);
    RK_CR_AREA
    RK_CR_ENTER
    LONG count = RK_ERR_OBJ_NOT_INIT;
    if (timer->opened)
    {
        count = 0L;
        if (timer->status.pending != 0UL)
        {
            memcpy(buffer, &timer->status.pending, sizeof(ULONG));
            timer->status.pending = 0UL;
            count = (LONG)sizeof(ULONG);
        }
    }
    RK_CR_EXIT
    return (count);
}

static LONG TimerWrite_(VOID *context, VOID const *buffer, ULONG bytes)
{
    RK_TIMER_DEVICE *const timer = context;
    if (bytes < sizeof(RK_TIMER_DEVICE_CONFIG))
        return (0L);
    RK_TIMER_DEVICE_CONFIG config;
    memcpy(&config, buffer, sizeof(config));
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (timer->opened)
    {
        err = timer->status.running ? RK_DEV_ERR_BUSY : TimerConfigure_(timer, &config);
    }
    RK_CR_EXIT
    return ((err == RK_ERR_SUCCESS) ? (LONG)sizeof(config) : (LONG)err);
}

static RK_ERR TimerIoctl_(VOID *context, RK_OPTION command, VOID *arg)
{
    RK_TIMER_DEVICE *const timer = context;
    RK_CR_AREA
    RK_CR_ENTER
    if (!timer->opened)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }
    RK_ERR err = RK_ERR_SUCCESS;
    switch (command)
    {
        case RK_DEV_IOCTL_START:
            if (timer->status.running)
                err = RK_DEV_ERR_BUSY;
            else
            {
                timer->status.running = RK_TRUE;
                timer->port->start(timer->context);
            }
            break;
        case RK_DEV_IOCTL_STOP:
            timer->port->stop(timer->context);
            timer->status.running = RK_FALSE;
            break;
        case RK_DEV_IOCTL_GET_STATUS:
#if (RK_CONF_ERR_CHECK == ON)
            if (arg == NULL)
            {
                err = RK_ERR_INVALID_PARAM;
                break;
            }
#endif
            *(RK_TIMER_DEVICE_STATUS *)arg = timer->status;
            break;
        case RK_DEV_IOCTL_SET_NOTIFY:
            timer->notify = (arg != NULL) ? *(RK_DEVICE_NOTIFY const *)arg :
                                           (RK_DEVICE_NOTIFY){0};
            break;
        default:
            err = RK_DEV_ERR_UNSUPPORTED;
            break;
    }
    RK_CR_EXIT
    return (err);
}

static RK_DEVICE_OPS const TimerOps_ = {
    .open = TimerOpen_, .close = TimerClose_, .read = TimerRead_,
    .write = TimerWrite_, .ioctl = TimerIoctl_
};

RK_ERR kTimerDeviceInit(RK_TIMER_DEVICE *timer,
                        RK_TIMER_DEVICE_PORT_OPS const *port, VOID *context)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((timer == NULL) || (port == NULL) || (port->configure == NULL) ||
        (port->start == NULL) || (port->stop == NULL) || (port->close == NULL))
        return (RK_ERR_INVALID_PARAM);
#endif
    *timer = (RK_TIMER_DEVICE){
        .device = {&TimerOps_, timer}, .port = port, .context = context
    };
    return (RK_ERR_SUCCESS);
}

VOID kTimerDeviceExpiredFromISR(RK_TIMER_DEVICE *timer)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!timer->opened || !timer->status.running)
    {
        RK_CR_EXIT
        return;
    }
    if (timer->status.pending != ULONG_MAX)
        timer->status.pending++;
    if (!timer->status.config.periodic)
        timer->status.running = RK_FALSE;
    RK_DEVICE_NOTIFY const notify = timer->notify;
    RK_CR_EXIT
    if (notify.callback != NULL)
        notify.callback(&timer->device, RK_TIMER_DEVICE_EVENT_EXPIRED, notify.arg);
}
