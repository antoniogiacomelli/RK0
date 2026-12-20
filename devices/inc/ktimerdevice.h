/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RK_TIMER_DEVICE_H
#define RK_TIMER_DEVICE_H

#include <kdevice.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RK_TIMER_DEVICE_EVENT_EXPIRED (1UL << 0)

typedef struct RK_TIMER_DEVICE RK_TIMER_DEVICE;

typedef struct
{
    ULONG periodUs;
    RK_BOOL periodic;
} RK_TIMER_DEVICE_CONFIG;

typedef struct
{
    /* All port operations run with interrupts masked and must return promptly. */
    /* Configure a stopped timer and report its actual period. On failure,
     * retain the previous configuration if the timer was already opened. */
    RK_ERR (*configure)(VOID *context, RK_TIMER_DEVICE *timer,
                        RK_TIMER_DEVICE_CONFIG const *config, ULONG *actualUs);
    VOID (*start)(VOID *context);
    VOID (*stop)(VOID *context);
    VOID (*close)(VOID *context);
} RK_TIMER_DEVICE_PORT_OPS;

typedef struct
{
    RK_TIMER_DEVICE_CONFIG config;
    ULONG actualPeriodUs;
    ULONG pending;
    RK_BOOL running;
} RK_TIMER_DEVICE_STATUS;

struct RK_TIMER_DEVICE
{
    RK_DEVICE device;
    RK_TIMER_DEVICE_PORT_OPS const *port;
    VOID *context;
    RK_TIMER_DEVICE_STATUS status;
    RK_DEVICE_NOTIFY notify;
    RK_BOOL opened;
};

RK_ERR kTimerDeviceInit(RK_TIMER_DEVICE *timer,
                        RK_TIMER_DEVICE_PORT_OPS const *port, VOID *context);
/* Called once for each expiration observed in the hardware ISR.
 * In one-shot mode the hardware must already have stopped. */
VOID kTimerDeviceExpiredFromISR(RK_TIMER_DEVICE *timer);

#ifdef __cplusplus
}
#endif
#endif
