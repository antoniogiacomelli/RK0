/* SPDX-License-Identifier: Apache-2.0 */
#include <ktty.h>
#include <limits.h>

static RK_ERR TTYOpen_(VOID *contextPtr, VOID const *configPtr)
{
    RK_TTY *const ttyPtr = contextPtr;
    RK_TTY_LINE const *const linePtr = configPtr;
#if (RK_CONF_ERR_CHECK == ON)
    if ((linePtr == NULL) || (linePtr->baud == 0UL) ||
        (linePtr->parity > RK_TTY_PARITY_ODD) ||
        ((linePtr->stopBits != 1U) && (linePtr->stopBits != 2U)))
        return (RK_ERR_INVALID_PARAM);
#endif
    RK_CR_AREA
    RK_CR_ENTER
    if (ttyPtr->opened)
    {
        RK_CR_EXIT
        return (RK_DEV_ERR_BUSY);
    }
    /* Reset the FIFOs only after the port accepts the line settings. */
    RK_ERR const err = ttyPtr->portOpsPtr->open(ttyPtr->contextPtr, ttyPtr, linePtr);
    if (err == RK_ERR_SUCCESS)
    {
        kFIFOInit(&ttyPtr->rx, ttyPtr->rx.bufPtr, ttyPtr->rx.capacity);
        kFIFOInit(&ttyPtr->tx, ttyPtr->tx.bufPtr, ttyPtr->tx.capacity);
        ttyPtr->line = *linePtr;
        ttyPtr->rxDropped = 0UL;
        ttyPtr->rxErrors = 0UL;
        ttyPtr->rxErrorFlags = 0UL;
        ttyPtr->opened = RK_TRUE;
    }
    RK_CR_EXIT
    return (err);
}

static RK_ERR TTYClose_(VOID *contextPtr)
{
    RK_TTY *const ttyPtr = contextPtr;
    RK_CR_AREA
    RK_CR_ENTER
    RK_ERR err = RK_ERR_OBJ_NOT_INIT;
    if (ttyPtr->opened)
    {
        err = RK_DEV_ERR_BUSY;
        /* The last byte can still be in the shift register after the FIFO drains. */
        if (kFIFOIsEmpty(&ttyPtr->tx) && ttyPtr->portOpsPtr->txIdle(ttyPtr->contextPtr))
        {
            ttyPtr->portOpsPtr->close(ttyPtr->contextPtr);
            ttyPtr->opened = RK_FALSE;
            ttyPtr->notify = (RK_DEVICE_NOTIFY){0};
            err = RK_ERR_SUCCESS;
        }
    }
    RK_CR_EXIT
    return (err);
}

static LONG TTYRead_(VOID *contextPtr, VOID *bufPtr, ULONG bytes)
{
    RK_TTY *const ttyPtr = contextPtr;
    RK_CR_AREA
    RK_CR_ENTER
    LONG const count = ttyPtr->opened ? (LONG)kFIFORead(&ttyPtr->rx, bufPtr, bytes) :
                                      (LONG)RK_ERR_OBJ_NOT_INIT;
    RK_CR_EXIT
    return (count);
}

static LONG TTYWrite_(VOID *contextPtr, VOID const *bufPtr, ULONG bytes)
{
    RK_TTY *const ttyPtr = contextPtr;
    RK_CR_AREA
    RK_CR_ENTER
    LONG count = RK_ERR_OBJ_NOT_INIT;
    if (ttyPtr->opened)
    {
        count = (LONG)kFIFOWrite(&ttyPtr->tx, bufPtr, bytes);
        if (count > 0L)
            ttyPtr->portOpsPtr->txInterrupt(ttyPtr->contextPtr, RK_TRUE);
    }
    RK_CR_EXIT
    return (count);
}

static RK_ERR TTYIoctl_(VOID *contextPtr, RK_OPTION command, VOID *argPtr)
{
    RK_TTY *const ttyPtr = contextPtr;
    RK_CR_AREA
    RK_CR_ENTER
    if (!ttyPtr->opened)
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
            if (argPtr == NULL)
            {
                err = RK_ERR_INVALID_PARAM;
                break;
            }
#endif
            RK_TTY_STATUS *const statusPtr = argPtr;
            *statusPtr = (RK_TTY_STATUS){
                .line = ttyPtr->line,
                .rxUsed = ttyPtr->rx.used, .rxCapacity = ttyPtr->rx.capacity,
                .txUsed = ttyPtr->tx.used, .txCapacity = ttyPtr->tx.capacity,
                .rxDropped = ttyPtr->rxDropped, .rxErrors = ttyPtr->rxErrors,
                .rxErrorFlags = ttyPtr->rxErrorFlags,
                .txIdle = (RK_BOOL)(kFIFOIsEmpty(&ttyPtr->tx) &&
                                    ttyPtr->portOpsPtr->txIdle(ttyPtr->contextPtr))
            };
            break;
        }
        case RK_DEV_IOCTL_SET_NOTIFY:
            ttyPtr->notify = (argPtr != NULL) ? *(RK_DEVICE_NOTIFY const *)argPtr :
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

RK_ERR kTTYInit(RK_TTY *ttyPtr, RK_TTY_INIT const *configPtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if ((ttyPtr == NULL) || (configPtr == NULL) || (configPtr->opsPtr == NULL) ||
        (configPtr->opsPtr->open == NULL) || (configPtr->opsPtr->close == NULL) ||
        (configPtr->opsPtr->txInterrupt == NULL) || (configPtr->opsPtr->txIdle == NULL))
        return (RK_ERR_INVALID_PARAM);
#endif
    RK_FIFO rx;
    RK_FIFO tx;
    RK_ERR err = kFIFOInit(&rx, configPtr->rxBufPtr, configPtr->rxCapacity);
    if (err != RK_ERR_SUCCESS)
        return (err);
    err = kFIFOInit(&tx, configPtr->txBufPtr, configPtr->txCapacity);
    if (err != RK_ERR_SUCCESS)
        return (err);
    *ttyPtr = (RK_TTY){
        .device = {&TTYOps_, ttyPtr}, .portOpsPtr = configPtr->opsPtr,
        .contextPtr = configPtr->contextPtr, .rx = rx, .tx = tx
    };
    return (RK_ERR_SUCCESS);
}

ULONG kTTYReceiveFromISR(RK_TTY *ttyPtr, VOID const *bufPtr, ULONG bytes)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!ttyPtr->opened)
    {
        RK_CR_EXIT
        return (0UL);
    }
    ULONG const count = kFIFOWrite(&ttyPtr->rx, bufPtr, bytes);
    /* A partial transfer can signal both data available and overflow. */
    ULONG const dropped = bytes - count;
    ttyPtr->rxDropped += (dropped > ULONG_MAX - ttyPtr->rxDropped) ?
                      ULONG_MAX - ttyPtr->rxDropped : dropped;
    ULONG events = (count != 0UL) ? RK_TTY_EVENT_RX_READY : 0UL;
    if (dropped != 0UL)
        events |= RK_TTY_EVENT_RX_ERROR;
    RK_DEVICE_NOTIFY const notify = ttyPtr->notify;
    RK_CR_EXIT
    if ((events != 0UL) && (notify.callbackPtr != NULL))
        notify.callbackPtr(&ttyPtr->device, events, notify.argPtr);
    return (count);
}

RK_BOOL kTTYTransmitFromISR(RK_TTY *ttyPtr, BYTE *bytePtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!ttyPtr->opened)
    {
        RK_CR_EXIT
        return (RK_FALSE);
    }
    /* Wake writers only on the transition from full to available space. */
    RK_BOOL const wasFull = kFIFOIsFull(&ttyPtr->tx);
    RK_BOOL const sent = (RK_BOOL)(kFIFORead(&ttyPtr->tx, bytePtr, 1UL) == 1UL);
    if (kFIFOIsEmpty(&ttyPtr->tx))
        ttyPtr->portOpsPtr->txInterrupt(ttyPtr->contextPtr, RK_FALSE);
    RK_DEVICE_NOTIFY const notify = ttyPtr->notify;
    RK_CR_EXIT
    if (wasFull && sent && (notify.callbackPtr != NULL))
        notify.callbackPtr(&ttyPtr->device, RK_TTY_EVENT_TX_SPACE, notify.argPtr);
    return (sent);
}

VOID kTTYReportRxErrorFromISR(RK_TTY *ttyPtr, ULONG flags)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!ttyPtr->opened || (flags == 0UL))
    {
        RK_CR_EXIT
        return;
    }
    if (ttyPtr->rxErrors != ULONG_MAX)
        ttyPtr->rxErrors++;
    ttyPtr->rxErrorFlags |= flags;
    RK_DEVICE_NOTIFY const notify = ttyPtr->notify;
    RK_CR_EXIT
    if (notify.callbackPtr != NULL)
        notify.callbackPtr(&ttyPtr->device, RK_TTY_EVENT_RX_ERROR, notify.argPtr);
}
