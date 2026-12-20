/* SPDX-License-Identifier: Apache-2.0 */
/* Portable device regression with mock peripherals and real IRQ delivery. */
#include <kapi.h>
#include <ktty.h>
#include <ktimerdevice.h>
#include <kwatchdog.h>
#include <stdio.h>
#include <string.h>

#define STACKSIZE 256U
RK_DECLARE_TASK(testHandle, TestTask, testStack, STACKSIZE)

static VOID Check_(RK_BOOL ok, CHAR const *where)
{
    if (!ok)
    {
        printf("DD FAIL %s\r\n", where);
        while (1) { }
    }
}

static VOID Require_(RK_ERR err, CHAR const *where)
{
    Check_((RK_BOOL)(err == RK_ERR_SUCCESS), where);
}

typedef struct
{
    RK_BOOL txInterrupt;
    RK_BOOL txIdle;
    RK_BOOL running;
    RK_BOOL failStart;
    RK_BOOL armOnFailure;
    ULONG refreshes;
    ULONG events;
    ULONG notifications;
    ULONG isrNotifications;
    RK_DEVICE *device;
} MOCK_PORT;

static RK_TTY *volatile irqTTY;
static RK_TIMER_DEVICE *volatile irqTimer;
static volatile RK_BOOL irqDone;

#if defined(QEMU_MACHINE_LM3S6965EVB)
#define TEST_IRQ_MASK 1UL
VOID GPIO_Handler(VOID)
#elif defined(QEMU_MACHINE_MICROBIT)
#define TEST_IRQ_MASK 1UL
VOID POWER_CLOCK_IRQHandler(VOID)
#else
#error "This regression requires a supported QEMU target"
#endif
{
    BYTE const byte = 0xA5U;
    if (irqTTY != NULL)
        kTTYReceiveFromISR(irqTTY, &byte, 1UL);
    if (irqTimer != NULL)
        kTimerDeviceExpiredFromISR(irqTimer);
    irqDone = RK_TRUE;
}

static VOID TriggerIRQ_(VOID)
{
    irqDone = RK_FALSE;
    RK_HW_REG(0xE000E100UL) = TEST_IRQ_MASK;
    RK_HW_REG(0xE000E200UL) = TEST_IRQ_MASK;
    RK_DSB
    RK_ISB
    for (ULONG spin = 0UL; !irqDone && (spin < 1000000UL); spin++)
        RK_NOP
    RK_HW_REG(0xE000E180UL) = TEST_IRQ_MASK;
    Check_(irqDone, "external interrupt executed");
}

static VOID Notify_(RK_DEVICE const *device, ULONG events, VOID *arg)
{
    MOCK_PORT *const mock = arg;
    Check_((RK_BOOL)(mock->device == device), "callback device");
    mock->events |= events;
    mock->notifications++;
    if (kIsISR())
    {
        mock->isrNotifications++;
        kEventSet(testHandle, RK_EVENT_1);
    }
}

static RK_ERR SerialOpen_(VOID *context, RK_TTY *tty, RK_TTY_LINE const *line)
{
    MOCK_PORT *const mock = context;
    Check_((RK_BOOL)(line->baud == 115200UL), "serial line");
    mock->device = &tty->device;
    mock->txInterrupt = RK_FALSE;
    mock->txIdle = RK_TRUE;
    return (RK_ERR_SUCCESS);
}

static VOID SerialClose_(VOID *context)
{
    MOCK_PORT *const mock = context;
    mock->txInterrupt = RK_FALSE;
    mock->device = NULL;
}

static VOID TxIRQ_(VOID *context, RK_BOOL enabled)
{
    MOCK_PORT *const mock = context;
    mock->txInterrupt = enabled;
    if (enabled)
        mock->txIdle = RK_FALSE;
}

static RK_BOOL TxIdle_(VOID const *context)
{
    MOCK_PORT const *const mock = context;
    return (mock->txIdle);
}

static RK_TTY_PORT_OPS const SerialOps_ = {
    SerialOpen_, SerialClose_, TxIRQ_, TxIdle_
};

static VOID CheckTTY_(VOID)
{
    RK_TTY tty;
    MOCK_PORT mock = {0};
    BYTE rx[5] K_ALIGN(RK_WORD_SIZE);
    BYTE tx[3] K_ALIGN(RK_WORD_SIZE);
    RK_TTY_INIT const init = {
        &SerialOps_, &mock, rx, sizeof(rx), tx, sizeof(tx)
    };
    RK_TTY_LINE const line = {115200UL, RK_TTY_PARITY_NONE, 1U};
    Require_(kTTYInit(&tty, &init), "TTY init");
    RK_DEVICE *const dev = &tty.device;
    Require_(kDevOpen(dev, &line), "TTY open");
    Check_((RK_BOOL)(kDevOpen(dev, &line) == RK_DEV_ERR_BUSY), "duplicate open");
    RK_DEVICE_NOTIFY notify = {Notify_, &mock};
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_SET_NOTIFY, &notify), "TTY callback");
    BYTE const input[] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U};
    BYTE output[8] = {0};
    Check_((RK_BOOL)(kDevRead(dev, output, sizeof(output)) == 0L), "empty RX");
    Check_((RK_BOOL)(kTTYReceiveFromISR(&tty, input, 4UL) == 4UL), "RX interrupt");
    Check_((RK_BOOL)(kDevRead(dev, output, 3UL) == 3L), "RX read");
    Check_((RK_BOOL)(kTTYReceiveFromISR(&tty, input + 4U, 4UL) == 4UL), "RX wrap");
    Check_((RK_BOOL)(kTTYReceiveFromISR(&tty, input, 1UL) == 0UL), "RX full");
    kTTYReportRxErrorFromISR(&tty, RK_TTY_ERROR_OVERRUN);
    Check_((RK_BOOL)(kDevRead(dev, output + 3U, 5UL) == 5L), "RX drain");
    Check_((RK_BOOL)(memcmp(input, output, sizeof(input)) == 0), "RX ordering");
    RK_TTY_STATUS status;
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_GET_STATUS, &status), "TTY status");
    Check_((RK_BOOL)((status.rxDropped == 1UL) && (status.rxErrors == 1UL) &&
                     (status.rxErrorFlags == RK_TTY_ERROR_OVERRUN) &&
                     (mock.events == (RK_TTY_EVENT_RX_READY | RK_TTY_EVENT_RX_ERROR))),
           "RX status and events");
    irqTTY = &tty;
    TriggerIRQ_();
    irqTTY = NULL;
    Require_(kEventGet(RK_EVENT_1, RK_EVENT_ANY, NULL, RK_NO_WAIT), "TTY IRQ task event");
    Check_((RK_BOOL)(mock.isrNotifications == 1UL &&
                     kDevRead(dev, output, 1UL) == 1L && output[0] == 0xA5U),
           "TTY hardware interrupt callback");

    Check_((RK_BOOL)(kDevWrite(dev, input, sizeof(input)) == 3L), "short TX write");
    Check_(mock.txInterrupt, "TX kick");
    Check_((RK_BOOL)(kDevWrite(dev, input + 3U, 1UL) == 0L), "full TX");
    Check_((RK_BOOL)(kDevClose(dev) == RK_DEV_ERR_BUSY), "close queued TX");
    Check_(kTTYTransmitFromISR(&tty, output), "TX interrupt");
    Check_((RK_BOOL)((mock.events & RK_TTY_EVENT_TX_SPACE) != 0UL), "TX space event");
    Check_((RK_BOOL)(kDevWrite(dev, input + 3U, 1UL) == 1L), "TX wrap");
    for (ULONG i = 1UL; i < 4UL; i++)
        Check_(kTTYTransmitFromISR(&tty, output + i), "TX drain");
    Check_((RK_BOOL)(memcmp(input, output, 4U) == 0), "TX ordering");
    Check_((RK_BOOL)(!mock.txInterrupt && !kTTYTransmitFromISR(&tty, output)), "TX empty IRQ");
    Check_((RK_BOOL)(kDevClose(dev) == RK_DEV_ERR_BUSY), "close shifting TX");
    Check_((RK_BOOL)(kDevWrite(dev, input, 1UL) == 1L && mock.txInterrupt), "TX rearm");
    Check_(kTTYTransmitFromISR(&tty, output), "TX final byte");
    mock.txIdle = RK_TRUE;
    Require_(kDevClose(dev), "TTY close");
    Check_((RK_BOOL)(kDevRead(dev, output, 1UL) == RK_ERR_OBJ_NOT_INIT), "closed read");
    Require_(kDevOpen(dev, &line), "TTY reopen");
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_GET_STATUS, &status), "reopened status");
    Check_((RK_BOOL)(status.rxDropped == 0UL && status.rxErrors == 0UL && status.txIdle), "reopen reset");
    ULONG const notifications = mock.notifications;
    kTTYReceiveFromISR(&tty, input, 1UL);
    Check_((RK_BOOL)(mock.notifications == notifications), "close removes callback");
    Require_(kDevClose(dev), "TTY final close");
}

static RK_ERR TimerConfigure_(VOID *context, RK_TIMER_DEVICE *timer,
                              RK_TIMER_DEVICE_CONFIG const *config, ULONG *actual)
{
    MOCK_PORT *const mock = context;
    if (config->periodUs > 1000000UL)
        return (RK_ERR_INVALID_PARAM);
    mock->device = &timer->device;
    *actual = config->periodUs + 1UL;
    return (RK_ERR_SUCCESS);
}

static VOID TimerStart_(VOID *context)
{
    ((MOCK_PORT *)context)->running = RK_TRUE;
}

static VOID TimerStop_(VOID *context)
{
    ((MOCK_PORT *)context)->running = RK_FALSE;
}

static RK_TIMER_DEVICE_PORT_OPS const TimerOps_ = {
    TimerConfigure_, TimerStart_, TimerStop_, TimerStop_
};

static VOID CheckTimer_(VOID)
{
    MOCK_PORT mock = {0};
    RK_TIMER_DEVICE timer;
    RK_TIMER_DEVICE_CONFIG config = {1000UL, RK_TRUE};
    Require_(kTimerDeviceInit(&timer, &TimerOps_, &mock), "timer init");
    RK_DEVICE *const dev = &timer.device;
    Require_(kDevOpen(dev, &config), "timer open");
    RK_DEVICE_NOTIFY notify = {Notify_, &mock};
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_SET_NOTIFY, &notify), "timer callback");
    ULONG expirations = 0UL;
    Check_((RK_BOOL)(kDevRead(dev, &expirations, sizeof(expirations)) == 0L), "timer empty");
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_START, NULL), "timer start");
    Check_(mock.running, "hardware running");
    Check_((RK_BOOL)(kDevWrite(dev, &config, sizeof(config)) == RK_DEV_ERR_BUSY), "running config");
    irqTimer = &timer;
    TriggerIRQ_();
    irqTimer = NULL;
    Require_(kEventGet(RK_EVENT_1, RK_EVENT_ANY, NULL, RK_NO_WAIT), "timer IRQ task event");
    Check_((RK_BOOL)(mock.isrNotifications == 1UL), "timer hardware interrupt callback");
    kTimerDeviceExpiredFromISR(&timer);
    Check_((RK_BOOL)(kDevRead(dev, &expirations, 1UL) == 0L), "short timer record");
    Check_((RK_BOOL)(kDevRead(dev, &expirations, sizeof(expirations)) == (LONG)sizeof(expirations) && expirations == 2UL), "timer count");
    Check_((RK_BOOL)(mock.notifications == 2UL && mock.events == RK_TIMER_DEVICE_EVENT_EXPIRED), "timer event");
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_STOP, NULL), "timer stop");
    Check_((RK_BOOL)!mock.running, "hardware stopped");
    kTimerDeviceExpiredFromISR(&timer);
    Check_((RK_BOOL)(kDevRead(dev, &expirations, sizeof(expirations)) == 0L), "stopped IRQ");
    config.periodUs = 2000UL;
    config.periodic = RK_FALSE;
    Check_((RK_BOOL)(kDevWrite(dev, &config, sizeof(config)) == (LONG)sizeof(config)), "one-shot config");
    RK_TIMER_DEVICE_STATUS status;
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_GET_STATUS, &status), "timer status");
    Check_((RK_BOOL)(status.actualPeriodUs == 2001UL && !status.running), "timer actual period");
    config.periodUs = 2000000UL;
    Check_((RK_BOOL)(kDevWrite(dev, &config, sizeof(config)) == RK_ERR_INVALID_PARAM), "unrepresentable timer period");
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_START, NULL), "one-shot start");
    mock.running = RK_FALSE; /* Hardware one-pulse mode. */
    kTimerDeviceExpiredFromISR(&timer);
    kTimerDeviceExpiredFromISR(&timer);
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_GET_STATUS, &status), "one-shot status");
    Check_((RK_BOOL)(!status.running && status.pending == 1UL && status.config.periodUs == 2000UL), "one-shot expiry");
    Require_(kDevClose(dev), "timer close");
}

static RK_ERR WatchdogOpen_(VOID *context, RK_WATCHDOG_CONFIG const *config,
                            ULONG *actual, RK_BOOL *reset)
{
    (void)context;
    *actual = config->timeoutMs + 1UL;
    *reset = RK_TRUE;
    return (RK_ERR_SUCCESS);
}

static RK_ERR WatchdogStart_(VOID *context, RK_BOOL *running)
{
    MOCK_PORT *const mock = context;
    *running = (RK_BOOL)(!mock->failStart || mock->armOnFailure);
    mock->running = *running;
    return (mock->failStart ? RK_DEV_ERR_IO : RK_ERR_SUCCESS);
}

static VOID WatchdogRefresh_(VOID *context)
{
    ((MOCK_PORT *)context)->refreshes++;
}

static RK_WATCHDOG_PORT_OPS const WatchdogOps_ = {
    WatchdogOpen_, WatchdogStart_, WatchdogRefresh_, TimerStop_
};

static VOID CheckWatchdog_(VOID)
{
    MOCK_PORT mock = {0};
    RK_WATCHDOG watchdog;
    RK_WATCHDOG_CONFIG const config = {2000UL};
    Require_(kWatchdogInit(&watchdog, &WatchdogOps_, &mock), "watchdog init");
    RK_DEVICE *const dev = &watchdog.device;
    Require_(kDevOpen(dev, &config), "watchdog open");
    RK_WATCHDOG_STATUS status;
    Check_((RK_BOOL)(kDevRead(dev, &status, sizeof(status)) == (LONG)sizeof(status)), "watchdog read");
    Check_((RK_BOOL)(!status.running && status.actualTimeoutMs == 2001UL && status.watchdogReset), "watchdog initial state");
    Require_(kDevClose(dev), "watchdog close before start");
    Require_(kDevOpen(dev, &config), "watchdog reopen");
    Check_((RK_BOOL)(kDevIoctl(dev, RK_DEV_IOCTL_REFRESH, NULL) == RK_DEV_ERR_NOT_RUNNING), "refresh before start");
    mock.failStart = RK_TRUE;
    Check_((RK_BOOL)(kDevIoctl(dev, RK_DEV_IOCTL_START, NULL) == RK_DEV_ERR_IO), "failed start");
    // cppcheck-suppress redundantAssignment
    mock.failStart = RK_FALSE;
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_START, NULL), "watchdog start retry");
    Check_((RK_BOOL)(mock.running && kDevClose(dev) == RK_DEV_ERR_BUSY), "running close");
    BYTE token = 0U;
    Check_((RK_BOOL)(kDevWrite(dev, &token, 1UL) == 1L), "watchdog write");
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_REFRESH, NULL), "watchdog refresh");
    Check_((RK_BOOL)(mock.refreshes == 2UL && kDevIoctl(dev, RK_DEV_IOCTL_STOP, NULL) == RK_DEV_ERR_UNSUPPORTED), "watchdog refresh count and stop");
    Require_(kDevIoctl(dev, RK_DEV_IOCTL_GET_STATUS, &status), "watchdog status");
    Check_((RK_BOOL)(status.running && !status.starting && status.startResult == RK_ERR_SUCCESS), "running status");

    RK_WATCHDOG failed;
    MOCK_PORT fail = {.failStart = RK_TRUE, .armOnFailure = RK_TRUE};
    Require_(kWatchdogInit(&failed, &WatchdogOps_, &fail), "failed watchdog init");
    Require_(kDevOpen(&failed.device, &config), "failed watchdog open");
    Check_((RK_BOOL)(kDevIoctl(&failed.device, RK_DEV_IOCTL_START, NULL) == RK_DEV_ERR_IO), "armed start failure");
    Require_(kDevIoctl(&failed.device, RK_DEV_IOCTL_GET_STATUS, &status), "armed failure status");
    Check_((RK_BOOL)(status.running && status.startResult == RK_DEV_ERR_IO && kDevClose(&failed.device) == RK_DEV_ERR_BUSY), "retain armed device");
    Require_(kDevIoctl(&failed.device, RK_DEV_IOCTL_REFRESH, NULL), "armed failure refresh");
}

VOID TestTask(VOID *args)
{
    RK_UNUSEARGS
    CheckTTY_();
    CheckTimer_();
    CheckWatchdog_();
    printf("DD PASS device drivers\r\n");
    while (1) { kSleep(1UL); }
}

VOID kApplicationInit(VOID)
{
    Require_(kTaskInit(&testHandle, TestTask, RK_NO_ARGS, "devices", testStack,
                       STACKSIZE, 2U, RK_PREEMPT), "test task");
}

int main(VOID)
{
    kCoreInit();
    kInit();
    return (0);
}
