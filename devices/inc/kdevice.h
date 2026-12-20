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
    RK_ERR (*open)(VOID *context, VOID const *config);
    RK_ERR (*close)(VOID *context);
    LONG (*read)(VOID *context, VOID *buffer, ULONG bytes);
    LONG (*write)(VOID *context, VOID const *buffer, ULONG bytes);
    RK_ERR (*ioctl)(VOID *context, RK_OPTION command, VOID *arg);
} RK_DEVICE_OPS;

struct RK_DEVICE
{
    RK_DEVICE_OPS const *ops;
    VOID *context;
};

typedef VOID (*RK_DEVICE_CALLBACK)(RK_DEVICE const *device, ULONG events, VOID *arg);

typedef struct
{
    RK_DEVICE_CALLBACK callback;
    VOID *arg;
} RK_DEVICE_NOTIFY;

/* Open and close are task-context operations. */
RK_ERR kDevOpen(RK_DEVICE const *device, VOID const *config);
RK_ERR kDevClose(RK_DEVICE const *device);
/* Nonblocking. Return bytes transferred, zero, or a negative error. */
LONG kDevRead(RK_DEVICE const *device, VOID *buffer, ULONG bytes);
LONG kDevWrite(RK_DEVICE const *device, VOID const *buffer, ULONG bytes);
RK_ERR kDevIoctl(RK_DEVICE const *device, RK_OPTION command, VOID *arg);

#ifdef __cplusplus
}
#endif
#endif
