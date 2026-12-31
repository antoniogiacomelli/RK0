/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RK_TTY_H
#define RK_TTY_H

#include <kdevice.h>
#include <kringbuf.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RK_TTY_EVENT_RX_READY (1UL << 0)
#define RK_TTY_EVENT_TX_SPACE (1UL << 1)
#define RK_TTY_EVENT_RX_ERROR (1UL << 2)

#define RK_TTY_ERROR_PARITY  (1UL << 0)
#define RK_TTY_ERROR_FRAMING (1UL << 1)
#define RK_TTY_ERROR_NOISE   (1UL << 2)
#define RK_TTY_ERROR_OVERRUN (1UL << 3)

#define RK_TTY_PARITY_NONE 0U
#define RK_TTY_PARITY_EVEN 1U
#define RK_TTY_PARITY_ODD  2U

typedef struct RK_TTY RK_TTY;

typedef struct
{
    ULONG baud;
    UINT parity;
    UINT stopBits;
} RK_TTY_LINE; /* Eight payload bits, with optional parity. */

typedef struct
{
    /* All port operations run with interrupts masked and must return promptly. */
    /* Open configures reception. Close releases the peripheral. */
    RK_ERR (*open)(VOID *contextPtr, RK_TTY *ttyPtr, RK_TTY_LINE const *linePtr);
    VOID (*close)(VOID *contextPtr);
    /* Request TX service. A polling port checks the transmitter itself. */
    VOID (*txInterrupt)(VOID *contextPtr, RK_BOOL enabled);
    /* True when both the peripheral's data and shift registers are empty. */
    RK_BOOL (*txIdle)(VOID const *contextPtr);
} RK_TTY_PORT_OPS;

typedef struct
{
    RK_TTY_PORT_OPS const *opsPtr;
    VOID *contextPtr;
    VOID *rxBufPtr;
    ULONG rxCapacity;
    VOID *txBufPtr;
    ULONG txCapacity;
} RK_TTY_INIT;

typedef struct
{
    RK_TTY_LINE line;
    ULONG rxUsed;
    ULONG rxCapacity;
    ULONG txUsed;
    ULONG txCapacity;
    ULONG rxDropped;
    ULONG rxErrors;
    ULONG rxErrorFlags;
    RK_BOOL txIdle;
} RK_TTY_STATUS;

struct RK_TTY
{
    RK_DEVICE device;
    RK_TTY_PORT_OPS const *portOpsPtr;
    VOID *contextPtr;
    RK_FIFO rx;
    RK_FIFO tx;
    RK_TTY_LINE line;
    RK_DEVICE_NOTIFY notify;
    ULONG rxDropped;
    ULONG rxErrors;
    ULONG rxErrorFlags;
    RK_BOOL opened;
};

/* Bind two separate word-aligned buffers. Capacities are in bytes. Keep the
 * buffers and port context valid throughout use. Open with an RK_TTY_LINE. */
RK_ERR kTTYInit(RK_TTY *ttyPtr, RK_TTY_INIT const *configPtr);
/* ISR-safe FIFO service, also usable by a polling driver in task context.
 * Return the number accepted and count excess bytes as dropped. */
ULONG kTTYReceiveFromISR(RK_TTY *ttyPtr, VOID const *bufPtr, ULONG bytes);
/* Return the next byte and disable txInterrupt when TX becomes empty. */
RK_BOOL kTTYTransmitFromISR(RK_TTY *ttyPtr, BYTE *bytePtr);
/* Record one receive error report and accumulate its flags until the next open. */
VOID kTTYReportRxErrorFromISR(RK_TTY *ttyPtr, ULONG flags);

#ifdef __cplusplus
}
#endif
#endif
