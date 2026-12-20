/* SPDX-License-Identifier: Apache-2.0 */
#include <ktty.h>
#include <limits.h>

static RK_ERR TTYOpen_(VOID *context, VOID const *config)
{
    RK_TTY *const tty = context;
    RK_TTY_LINE const *const line = config;
#if (RK_CONF_ERR_CHECK == ON)
    if ((line == NULL) || (line->baud == 0UL) ||
        (line->parity > RK_TTY_PARITY_ODD) ||
        ((line->stopBits != 1U) && (line->stopBits != 2U)))
        return (RK_ERR_INVALID_PARAM);
#endif
    RK_CR_AREA
    RK_CR_ENTER
    if (tty->opened)
    {
        RK_CR_EXIT
        return (RK_DEV_ERR_BUSY);
    }
    RK_ERR const err = tty->port->open(tty->context, tty, line);
    if (err == RK_ERR_SUCCESS)
    {
        kFIFOInit(&tty->rx, tty->rx.bufPtr, tty->rx.capacity);
        kFIFOInit(&tty->tx, tty->tx.bufPtr, tty->tx.capacity);
        tty->line = *line;
        tty->rxDropped = 0UL;
        tty->rxErrors = 0UL;
        tty->rxErrorFlags = 0UL;
        tty->opened = RK_TRUE;
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR TTYClose_(VOID *context)
{
    RK_TTY *const tty = context;
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (tty->opened)
    {
        err = RK_DEV_ERR_BUSY;
        if (kFIFOIsEmpty(&tty->tx) && tty->port->txIdle(tty->context))
        {
            tty->port->close(tty->context);
            tty->opened = RK_FALSE;
            tty->notify = (RK_DEVICE_NOTIFY){0};
            err = RK_ERR_SUCCESS;
        }
    }
    RK_CR_EXIT
    return (err);
}

static LONG TTYRead_(VOID *context, VOID *buffer, ULONG bytes)
{
    RK_TTY *const tty = context;
    RK_CR_AREA
    RK_CR_ENTER
    LONG const count = tty->opened ? (LONG)kFIFORead(&tty->rx, buffer, bytes) :
                                   (LONG)RK_ERR_OBJ_NOT_INIT;
    RK_CR_EXIT
    return (count);
}

static LONG TTYWrite_(VOID *context, VOID const *buffer, ULONG bytes)
{
    RK_TTY *const tty = context;
    RK_CR_AREA
    RK_CR_ENTER
    LONG count = RK_ERR_OBJ_NOT_INIT;
    if (tty->opened)
    {
        count = (LONG)kFIFOWrite(&tty->tx, buffer, bytes);
        if (count > 0L)
            tty->port->txInterrupt(tty->context, RK_TRUE);
    }
    RK_CR_EXIT
    return (count);
}

static RK_ERR TTYIoctl_(VOID *context, RK_OPTION command, VOID *arg)
{
    RK_TTY *const tty = context;
    RK_CR_AREA
    RK_CR_ENTER
    if (!tty->opened)
    {
        RK_CR_EXIT
        return (RK_ERR_OBJ_NOT_INIT);
    }
    RK_ERR err = RK_ERR_SUCCESS;
    switch (command)
    {
        case RK_DEV_IOCTL_GET_STATUS:
        {
#if (RK_CONF_ERR_CHECK == ON)
            if (arg == NULL)
            {
                err = RK_ERR_INVALID_PARAM;
                break;
            }
#endif
            RK_TTY_STATUS *const status = arg;
            *status = (RK_TTY_STATUS){
                .line = tty->line,
                .rxUsed = tty->rx.used, .rxCapacity = tty->rx.capacity,
                .txUsed = tty->tx.used, .txCapacity = tty->tx.capacity,
                .rxDropped = tty->rxDropped, .rxErrors = tty->rxErrors,
                .rxErrorFlags = tty->rxErrorFlags,
                .txIdle = (RK_BOOL)(kFIFOIsEmpty(&tty->tx) &&
                                    tty->port->txIdle(tty->context))
            };
            break;
        }
        case RK_DEV_IOCTL_SET_NOTIFY:
            tty->notify = (arg != NULL) ? *(RK_DEVICE_NOTIFY const *)arg :
                                         (RK_DEVICE_NOTIFY){0};
            break;
        default:
            err = RK_DEV_ERR_UNSUPPORTED;
            break;
    }
    RK_CR_EXIT
    return (err);
}

static RK_DEVICE_OPS const TTYOps_ = {
    .open = TTYOpen_, .close = TTYClose_, .read = TTYRead_,
    .write = TTYWrite_, .ioctl = TTYIoctl_
};

RK_ERR kTTYInit(RK_TTY *tty, RK_TTY_INIT const *config)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((tty == NULL) || (config == NULL) || (config->ops == NULL) ||
        (config->ops->open == NULL) || (config->ops->close == NULL) ||
        (config->ops->txInterrupt == NULL) || (config->ops->txIdle == NULL))
        return (RK_ERR_INVALID_PARAM);
#endif
    RK_FIFO rx;
    RK_FIFO tx;
    RK_ERR err = kFIFOInit(&rx, config->rxStorage, config->rxCapacity);
    if (err != RK_ERR_SUCCESS)
        return (err);
    err = kFIFOInit(&tx, config->txStorage, config->txCapacity);
    if (err != RK_ERR_SUCCESS)
        return (err);
    *tty = (RK_TTY){
        .device = {&TTYOps_, tty}, .port = config->ops,
        .context = config->context, .rx = rx, .tx = tx
    };
    return (RK_ERR_SUCCESS);
}

ULONG kTTYReceiveFromISR(RK_TTY *tty, VOID const *buffer, ULONG bytes)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!tty->opened)
    {
        RK_CR_EXIT
        return (0UL);
    }
    ULONG const count = kFIFOWrite(&tty->rx, buffer, bytes);
    ULONG const dropped = bytes - count;
    tty->rxDropped += (dropped > ULONG_MAX - tty->rxDropped) ?
                      ULONG_MAX - tty->rxDropped : dropped;
    ULONG events = (count != 0UL) ? RK_TTY_EVENT_RX_READY : 0UL;
    if (dropped != 0UL)
        events |= RK_TTY_EVENT_RX_ERROR;
    RK_DEVICE_NOTIFY const notify = tty->notify;
    RK_CR_EXIT
    if ((events != 0UL) && (notify.callback != NULL))
        notify.callback(&tty->device, events, notify.arg);
    return (count);
}

RK_BOOL kTTYTransmitFromISR(RK_TTY *tty, BYTE *byte)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!tty->opened)
    {
        RK_CR_EXIT
        return (RK_FALSE);
    }
    RK_BOOL const wasFull = kFIFOIsFull(&tty->tx);
    RK_BOOL const sent = (RK_BOOL)(kFIFORead(&tty->tx, byte, 1UL) == 1UL);
    if (kFIFOIsEmpty(&tty->tx))
        tty->port->txInterrupt(tty->context, RK_FALSE);
    RK_DEVICE_NOTIFY const notify = tty->notify;
    RK_CR_EXIT
    if (wasFull && sent && (notify.callback != NULL))
        notify.callback(&tty->device, RK_TTY_EVENT_TX_SPACE, notify.arg);
    return (sent);
}

VOID kTTYReportRxErrorFromISR(RK_TTY *tty, ULONG flags)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!tty->opened || (flags == 0UL))
    {
        RK_CR_EXIT
        return;
    }
    if (tty->rxErrors != ULONG_MAX)
        tty->rxErrors++;
    tty->rxErrorFlags |= flags;
    RK_DEVICE_NOTIFY const notify = tty->notify;
    RK_CR_EXIT
    if (notify.callback != NULL)
        notify.callback(&tty->device, RK_TTY_EVENT_RX_ERROR, notify.arg);
}
