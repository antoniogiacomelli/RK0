/* SPDX-License-Identifier: Apache-2.0 */
#include <ktimerdevice.h>
#include <kcoredefs.h>
#include <limits.h>
#include <string.h>

/* Configure a stopped device. The caller holds the critical section. */
static RK_ERR TimerConfigure_(RK_TIMER_DEVICE *timerPtr,
                              RK_TIMER_DEVICE_CONFIG const *configPtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((configPtr == NULL) || (configPtr->periodUs == 0UL) ||
        (configPtr->periodic > RK_TRUE))
        return (RK_ERR_INVALID_PARAM);
#endif
    ULONG actual;
    RK_ERR const err = timerPtr->portOpsPtr->configure(timerPtr->contextPtr,
                                                       timerPtr, configPtr, &actual);
    if (err == RK_ERR_SUCCESS)
    {
        timerPtr->status.config = *configPtr;
        timerPtr->status.actualPeriodUs = actual;
    }
    return (err);
}

static RK_ERR TimerOpen_(VOID *contextPtr, VOID const *configPtr)
{
    RK_TIMER_DEVICE *const timerPtr = contextPtr;
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_DEV_ERR_BUSY;
    if (!timerPtr->opened)
    {
        err = TimerConfigure_(timerPtr, configPtr);
        if (err == RK_ERR_SUCCESS)
        {
            timerPtr->status.pending = 0UL;
            timerPtr->status.running = RK_FALSE;
            timerPtr->opened = RK_TRUE;
        }
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR TimerClose_(VOID *contextPtr)
{
    RK_TIMER_DEVICE *const timerPtr = contextPtr;
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (timerPtr->opened)
    {
        timerPtr->portOpsPtr->close(timerPtr->contextPtr);
        timerPtr->status.running = RK_FALSE;
        timerPtr->opened = RK_FALSE;
        timerPtr->notify = (RK_DEVICE_NOTIFY){0};
        err = RK_ERR_SUCCESS;
    }
    RK_CR_EXIT
    return (err);
}

static LONG TimerRead_(VOID *contextPtr, VOID *bufPtr, ULONG bytes)
{
    RK_TIMER_DEVICE *const timerPtr = contextPtr;
    if (bytes < sizeof(ULONG))
        return (0L);
    RK_CR_AREA
    RK_CR_ENTER
    LONG count = RK_ERR_OBJ_NOT_INIT;
    if (timerPtr->opened)
    {
        count = 0L;
        if (timerPtr->status.pending != 0UL)
        {
            /* Keep the copy and clear together so an ISR cannot lose an expiry. */
            memcpy(bufPtr, &timerPtr->status.pending, sizeof(ULONG));
            timerPtr->status.pending = 0UL;
            count = (LONG)sizeof(ULONG);
        }
    }
    RK_CR_EXIT
    return (count);
}

static LONG TimerWrite_(VOID *contextPtr, VOID const *bufPtr, ULONG bytes)
{
    RK_TIMER_DEVICE *const timerPtr = contextPtr;
    if (bytes < sizeof(RK_TIMER_DEVICE_CONFIG))
        return (0L);
    RK_TIMER_DEVICE_CONFIG config;
    memcpy(&config, bufPtr, sizeof(config));
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (timerPtr->opened)
    {
        err = timerPtr->status.running ? RK_DEV_ERR_BUSY : TimerConfigure_(timerPtr, &config);
    }
    RK_CR_EXIT
    return ((err == RK_ERR_SUCCESS) ? (LONG)sizeof(config) : (LONG)err);
}

static RK_ERR TimerIoctl_(VOID *contextPtr, RK_OPTION command, VOID *argPtr)
{
    RK_TIMER_DEVICE *const timerPtr = contextPtr;
    RK_CR_AREA
    RK_CR_ENTER
    if (!timerPtr->opened)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }
    RK_ERR err = RK_ERR_SUCCESS;
    switch (command)
    {
        case RK_DEV_IOCTL_START:
            if (timerPtr->status.running)
                err = RK_DEV_ERR_BUSY;
            else
            {
                timerPtr->status.running = RK_TRUE;
                timerPtr->portOpsPtr->start(timerPtr->contextPtr);
            }
            break;
        case RK_DEV_IOCTL_STOP:
            timerPtr->portOpsPtr->stop(timerPtr->contextPtr);
            timerPtr->status.running = RK_FALSE;
            break;
        case RK_DEV_IOCTL_GET_STATUS:
#if (RK_CONF_ERR_CHECK == ON)
            if (argPtr == NULL)
            {
                err = RK_ERR_INVALID_PARAM;
                break;
            }
#endif
            *(RK_TIMER_DEVICE_STATUS *)argPtr = timerPtr->status;
            break;
        case RK_DEV_IOCTL_SET_NOTIFY:
            timerPtr->notify = (argPtr != NULL) ? *(RK_DEVICE_NOTIFY const *)argPtr :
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

RK_ERR kTimerDeviceInit(RK_TIMER_DEVICE *timerPtr,
                        RK_TIMER_DEVICE_PORT_OPS const *portOpsPtr, VOID *contextPtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((timerPtr == NULL) || (portOpsPtr == NULL) || (portOpsPtr->configure == NULL) ||
        (portOpsPtr->start == NULL) || (portOpsPtr->stop == NULL) || (portOpsPtr->close == NULL))
        return (RK_ERR_INVALID_PARAM);
#endif
    *timerPtr = (RK_TIMER_DEVICE){
        .device = {&TimerOps_, timerPtr}, .portOpsPtr = portOpsPtr, .contextPtr = contextPtr
    };
    return (RK_ERR_SUCCESS);
}

VOID kTimerDeviceExpiredFromISR(RK_TIMER_DEVICE *timerPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!timerPtr->opened || !timerPtr->status.running)
    {
        RK_CR_EXIT
        return;
    }
    /* Commit the count and one-shot state before the callback observes them. */
    if (timerPtr->status.pending != ULONG_MAX)
        timerPtr->status.pending++;
    if (!timerPtr->status.config.periodic)
        timerPtr->status.running = RK_FALSE;
    RK_DEVICE_NOTIFY const notify = timerPtr->notify;
    RK_CR_EXIT
    if (notify.callbackPtr != NULL)
        notify.callbackPtr(&timerPtr->device, RK_TIMER_DEVICE_EVENT_EXPIRED, notify.argPtr);
}
