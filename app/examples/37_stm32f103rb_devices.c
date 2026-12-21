/* SPDX-License-Identifier: Apache-2.0 */
/* USART2 TTY echo, TIM2 periodic wakeup and software-start IWDG. */
#include <kapi.h>
#include <kstm32f103rb_devices.h>
#include <qemu_uart.h>
#include <stdio.h>
#include <string.h>

#define STACKSIZE 384U
#define TTY_RX_EVENT RK_EVENT_1
#define TTY_TX_EVENT RK_EVENT_2
#define TIMER_EVENT  RK_EVENT_3
#define TTY_ERR_EVENT RK_EVENT_4

RK_DECLARE_TASK(deviceHandle, DeviceTask, deviceStack, STACKSIZE)

static RK_TTY tty;
static RK_TIMER_DEVICE timer;
static RK_WATCHDOG watchdog;
static BYTE rxBuf[128] K_ALIGN(RK_WORD_SIZE);
static BYTE txBuf[128] K_ALIGN(RK_WORD_SIZE);
static RK_STM32F103_IRQ_CONFIG irqConfig = {5U};
static RK_STM32F103_IWDG_CONFIG iwdgConfig = {40000UL};

VOID TIM2_IRQHandler(VOID)
{
    kSTM32F103TIM2IRQ();
}

static VOID Require_(RK_ERR err)
{
    if (err != RK_ERR_SUCCESS)
    {
        kPuts("Device operation failed\r\n");
        while (1) { }
    }
}

/* Write a complete diagnostic string through the TTY, waiting for TX space. */
static VOID TTYPrint_(CHAR const *bufPtr)
{
    ULONG remaining = strlen(bufPtr);
    while (remaining != 0UL)
    {
        LONG const count = kDevWrite(&tty.device, bufPtr, remaining);
        if (count < 0L)
            Require_((RK_ERR)count);
        if (count == 0L)
        {
            Require_(kEventGet(TTY_TX_EVENT, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER));
        }
        else
        {
            bufPtr += count;
            remaining -= (ULONG)count;
        }
    }
}

static VOID Notify_(RK_DEVICE const *devicePtr, ULONG events, VOID *argPtr)
{
    (void)argPtr;
    RK_TASK_EVENT flags = 0UL;
    if (devicePtr == &tty.device)
    {
        if ((events & RK_TTY_EVENT_RX_READY) != 0UL)
            flags |= TTY_RX_EVENT;
        if ((events & RK_TTY_EVENT_TX_SPACE) != 0UL)
            flags |= TTY_TX_EVENT;
        if ((events & RK_TTY_EVENT_RX_ERROR) != 0UL)
            flags |= TTY_ERR_EVENT;
    }
    else if (devicePtr == &timer.device)
        flags = TIMER_EVENT;
    if (flags != 0UL)
        kEventSet(deviceHandle, flags);
}

VOID DeviceTask(VOID *argsPtr)
{
    (void)argsPtr;
    RK_TTY_INIT const init = {
        .opsPtr = &RK_STM32F103_USART2_OPS, .contextPtr = &irqConfig,
        .rxBufPtr = rxBuf, .rxCapacity = sizeof(rxBuf),
        .txBufPtr = txBuf, .txCapacity = sizeof(txBuf)
    };
    RK_TTY_LINE const line = {115200UL, RK_TTY_PARITY_NONE, 1U};
    RK_TIMER_DEVICE_CONFIG const period = {250000UL, RK_TRUE};
    RK_WATCHDOG_CONFIG const timeout = {2000UL};
    RK_DEVICE_NOTIFY notify = {Notify_, NULL};

    Require_(kTTYInit(&tty, &init));
    Require_(kTimerDeviceInit(&timer, &RK_STM32F103_TIM2_OPS, &irqConfig));
    Require_(kWatchdogInit(&watchdog, &RK_STM32F103_IWDG_OPS, &iwdgConfig));
    RK_ERR openResult = kDevOpen(&tty.device, &line);
    while (openResult == RK_DEV_ERR_BUSY)
    {
        /* Finish any earlier polled console transmission before handover. */
        kSleep(1UL);
        openResult = kDevOpen(&tty.device, &line);
    }
    Require_(openResult);
    Require_(kDevOpen(&timer.device, &period));
    Require_(kDevOpen(&watchdog.device, &timeout));
    Require_(kDevIoctl(&tty.device, RK_DEV_IOCTL_SET_NOTIFY, &notify));
    Require_(kDevIoctl(&timer.device, RK_DEV_IOCTL_SET_NOTIFY, &notify));
    Require_(kDevIoctl(&timer.device, RK_DEV_IOCTL_START, NULL));
    TTYPrint_("USART2 echo on ST-LINK VCP, 115200 8N1. Send w to start IWDG.\r\n");

    RK_BOOL armed = RK_FALSE;
    BYTE pending = 0U;
    RK_BOOL haveByte = RK_FALSE;
    ULONG timerExpirations = 0UL;
    ULONG reportExpirations = 0UL;
    ULONG echoedBytes = 0UL;
    ULONG watchdogRefreshes = 0UL;
    while (1)
    {
        ULONG expirations;
        if (kDevRead(&timer.device, &expirations, sizeof(expirations)) > 0L)
        {
            timerExpirations += expirations;
            reportExpirations += expirations;
            if (armed)
            {
                Require_(kDevIoctl(&watchdog.device, RK_DEV_IOCTL_REFRESH, NULL));
                watchdogRefreshes++;
            }
            /* Four 250 ms expirations make approximately one second. */
            if (reportExpirations >= 4UL)
            {
                RK_TTY_STATUS status;
                Require_(kDevIoctl(&tty.device, RK_DEV_IOCTL_GET_STATUS, &status));
                CHAR reportBuf[128];
                snprintf(reportBuf, sizeof(reportBuf),
                         "TIM2=%lu TTY echoed=%lu dropped=%lu errors=%lu "
                         "IWDG=%s refreshes=%lu\r\n",
                         timerExpirations, echoedBytes, status.rxDropped,
                         status.rxErrors, armed ? "armed" : "idle", watchdogRefreshes);
                TTYPrint_(reportBuf);
                reportExpirations %= 4UL;
            }
        }

        if (!haveByte && (kDevRead(&tty.device, &pending, 1UL) == 1L))
        {
            haveByte = RK_TRUE;
            if ((pending == (BYTE)'w') && !armed)
            {
                Require_(kDevIoctl(&watchdog.device, RK_DEV_IOCTL_START, NULL));
                armed = RK_TRUE;
                TTYPrint_("\r\nWatchdog armed.\r\n");
            }
        }
        if (haveByte && (kDevWrite(&tty.device, &pending, 1UL) == 1L))
        {
            haveByte = RK_FALSE;
            echoedBytes++;
            continue;
        }
        RK_TASK_EVENT flags = 0UL;
        RK_ERR const err = kEventGet(TTY_RX_EVENT | TTY_TX_EVENT | TTY_ERR_EVENT | TIMER_EVENT,
                                     RK_EVENT_ANY, &flags, RK_MS_TO_TICKS(1500UL));
        if (err == RK_ERR_TIMEOUT)
        {
            TTYPrint_("No device events for 1500 ms. Check TIM2 interrupts.\r\n");
            continue;
        }
        Require_(err);
        if ((flags & TTY_ERR_EVENT) != 0UL)
        {
            TTYPrint_("TTY receive error or overflow.\r\n");
        }
    }
}

VOID kApplicationInit(VOID)
{
    Require_(kTaskInit(&deviceHandle, DeviceTask, RK_NO_ARGS, "devices",
                       deviceStack, STACKSIZE, 3U, RK_PREEMPT));
}

int main(VOID)
{
    kCoreInit();
    kInit();
    return (0);
}
