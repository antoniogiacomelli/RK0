/* SPDX-License-Identifier: Apache-2.0 */
#include <kdevice.h>
#include <kcoredefs.h>
#include <stddef.h>
#include <limits.h>

#if (RK_CONF_ERR_CHECK == ON)
static RK_BOOL DeviceValid_(RK_DEVICE const *device)
{
    return ((RK_BOOL)((device != NULL) && (device->ops != NULL)));
}
#endif

RK_ERR kDevOpen(RK_DEVICE const *device, VOID const *config)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(device))
        return (RK_ERR_INVALID_PARAM);
    if (kIsISR())
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
#endif
    if (device->ops->open == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    return (device->ops->open(device->context, config));
}

RK_ERR kDevClose(RK_DEVICE const *device)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(device))
        return (RK_ERR_INVALID_PARAM);
    if (kIsISR())
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
#endif
    if (device->ops->close == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    return (device->ops->close(device->context));
}

LONG kDevRead(RK_DEVICE const *device, VOID *buffer, ULONG bytes)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(device) || ((buffer == NULL) && (bytes != 0UL)) ||
        (bytes > (ULONG)LONG_MAX))
        return (RK_ERR_INVALID_PARAM);
#endif
    if (device->ops->read == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    if (bytes == 0UL)
        return (0L);
    return (device->ops->read(device->context, buffer, bytes));
}

LONG kDevWrite(RK_DEVICE const *device, VOID const *buffer, ULONG bytes)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(device) || ((buffer == NULL) && (bytes != 0UL)) ||
        (bytes > (ULONG)LONG_MAX))
        return (RK_ERR_INVALID_PARAM);
#endif
    if (device->ops->write == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    if (bytes == 0UL)
        return (0L);
    return (device->ops->write(device->context, buffer, bytes));
}

RK_ERR kDevIoctl(RK_DEVICE const *device, RK_OPTION command, VOID *arg)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(device))
        return (RK_ERR_INVALID_PARAM);
#endif
    if (device->ops->ioctl == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    return (device->ops->ioctl(device->context, command, arg));
}
