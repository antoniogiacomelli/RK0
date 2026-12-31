/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RK_DEVICE_H
#define RK_DEVICE_H

#include <kcommondefs.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RK_DEV_ERR_BUSY        ((RK_ERR)-600)
#define RK_DEV_ERR_UNSUPPORTED ((RK_ERR)-601)
#define RK_DEV_ERR_IO          ((RK_ERR)-602)
#define RK_DEV_ERR_NOT_RUNNING ((RK_ERR)-603)

/* Common ioctl commands. Device-specific commands may follow these. */
enum
{
    RK_DEV_IOCTL_GET_STATUS = 1,
    RK_DEV_IOCTL_SET_NOTIFY,
    RK_DEV_IOCTL_START,
    RK_DEV_IOCTL_STOP,
    RK_DEV_IOCTL_REFRESH
};

typedef struct RK_DEVICE RK_DEVICE;

typedef struct
{
    RK_ERR (*open)(VOID *contextPtr, VOID const *configPtr);
    RK_ERR (*close)(VOID *contextPtr);
    LONG (*read)(VOID *contextPtr, VOID *bufPtr, ULONG bytes);
    LONG (*write)(VOID *contextPtr, VOID const *bufPtr, ULONG bytes);
    RK_ERR (*ioctl)(VOID *contextPtr, RK_OPTION command, VOID *argPtr);
} RK_DEVICE_OPS;

/* The generic interface passes contextPtr to every operation. The supplied
 * drivers use it to recover the enclosing device and its hardware port. */
struct RK_DEVICE
{
    RK_DEVICE_OPS const *opsPtr;
    VOID *contextPtr;
};

/* A port may notify from an ISR or a polling task, possibly with interrupts
 * masked. Keep the callback short and non-blocking. Events form a bit mask. */
typedef VOID (*RK_DEVICE_CALLBACK)(RK_DEVICE const *devicePtr, ULONG events, VOID *argPtr);

typedef struct
{
    RK_DEVICE_CALLBACK callbackPtr;
    VOID *argPtr;
} RK_DEVICE_NOTIFY;

/* Open and close are task-context operations. */
RK_ERR kDevOpen(RK_DEVICE const *devicePtr, VOID const *configPtr);
RK_ERR kDevClose(RK_DEVICE const *devicePtr);
/* Nonblocking. Return bytes transferred, zero, or a negative error. */
LONG kDevRead(RK_DEVICE const *devicePtr, VOID *bufPtr, ULONG bytes);
LONG kDevWrite(RK_DEVICE const *devicePtr, VOID const *bufPtr, ULONG bytes);
/* GET_STATUS copies a device-specific status record to argPtr. SET_NOTIFY
 * copies an RK_DEVICE_NOTIFY into a supporting device, or clears it on NULL. */
RK_ERR kDevIoctl(RK_DEVICE const *devicePtr, RK_OPTION command, VOID *argPtr);

#ifdef __cplusplus
}
#endif
#endif
