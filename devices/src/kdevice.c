/* SPDX-License-Identifier: Apache-2.0 */
#include <kdevice.h>
#include <kcoredefs.h>
#include <stddef.h>
#include <limits.h>

/* Dispatch through the device's operation table. Each driver protects its
 * own state so it can release the interrupt mask during slow hardware waits. */
#if (RK_CONF_ERR_CHECK == ON)
static RK_BOOL DeviceValid_(RK_DEVICE const *devicePtr)
{
    return ((RK_BOOL)((devicePtr != NULL) && (devicePtr->opsPtr != NULL)));
}
#endif

RK_ERR kDevOpen(RK_DEVICE const *devicePtr, VOID const *configPtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(devicePtr))
        return (RK_ERR_INVALID_PARAM);
    if (kIsISR())
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
#endif
    if (devicePtr->opsPtr->open == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    return (devicePtr->opsPtr->open(devicePtr->contextPtr, configPtr));
}

RK_ERR kDevClose(RK_DEVICE const *devicePtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(devicePtr))
        return (RK_ERR_INVALID_PARAM);
    if (kIsISR())
        return (RK_ERR_INVALID_ISR_PRIMITIVE);
#endif
    if (devicePtr->opsPtr->close == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    return (devicePtr->opsPtr->close(devicePtr->contextPtr));
}

LONG kDevRead(RK_DEVICE const *devicePtr, VOID *bufPtr, ULONG bytes)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(devicePtr) || ((bufPtr == NULL) && (bytes != 0UL)) ||
        (bytes > (ULONG)LONG_MAX))
        return (RK_ERR_INVALID_PARAM);
#endif
    if (devicePtr->opsPtr->read == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    if (bytes == 0UL)
        return (0L);
    return (devicePtr->opsPtr->read(devicePtr->contextPtr, bufPtr, bytes));
}

LONG kDevWrite(RK_DEVICE const *devicePtr, VOID const *bufPtr, ULONG bytes)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(devicePtr) || ((bufPtr == NULL) && (bytes != 0UL)) ||
        (bytes > (ULONG)LONG_MAX))
        return (RK_ERR_INVALID_PARAM);
#endif
    if (devicePtr->opsPtr->write == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    if (bytes == 0UL)
        return (0L);
    return (devicePtr->opsPtr->write(devicePtr->contextPtr, bufPtr, bytes));
}

RK_ERR kDevIoctl(RK_DEVICE const *devicePtr, RK_OPTION command, VOID *argPtr)
{
#if (RK_CONF_ERR_CHECK == ON)
    if (!DeviceValid_(devicePtr))
        return (RK_ERR_INVALID_PARAM);
#endif
    if (devicePtr->opsPtr->ioctl == NULL)
        return (RK_DEV_ERR_UNSUPPORTED);
    return (devicePtr->opsPtr->ioctl(devicePtr->contextPtr, command, argPtr));
}
