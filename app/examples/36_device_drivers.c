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

static VOID Check_(RK_BOOL ok, CHAR const *wherePtr)
{
    if (!ok)
    {
        printf("DD FAIL %s\r\n", wherePtr);
        while (1) { }
    }
}

static VOID Require_(RK_ERR err, CHAR const *wherePtr)
{
    Check_((RK_BOOL)(err == RK_ERR_SUCCESS), wherePtr);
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
    RK_DEVICE *devicePtr;
} MOCK_PORT;

static RK_TTY *volatile irqTTYPtr;
static RK_TIMER_DEVICE *volatile irqTimerPtr;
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
    if (irqTTYPtr != NULL)
        kTTYReceiveFromISR(irqTTYPtr, &byte, 1UL);
    if (irqTimerPtr != NULL)
        kTimerDeviceExpiredFromISR(irqTimerPtr);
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

static VOID Notify_(RK_DEVICE const *devicePtr, ULONG events, VOID *argPtr)
{
    MOCK_PORT *const mockPtr = argPtr;
    Check_((RK_BOOL)(mockPtr->devicePtr == devicePtr), "callback device");
    mockPtr->events |= events;
    mockPtr->notifications++;
    if (kIsISR())
    {
        mockPtr->isrNotifications++;
        kEventSet(testHandle, RK_EVENT_1);
    }
}

static RK_ERR SerialOpen_(VOID *contextPtr, RK_TTY *ttyPtr, RK_TTY_LINE const *linePtr)
{
    MOCK_PORT *const mockPtr = contextPtr;
    Check_((RK_BOOL)(linePtr->baud == 115200UL), "serial line");
    mockPtr->devicePtr = &ttyPtr->device;
    mockPtr->txInterrupt = RK_FALSE;
    mockPtr->txIdle = RK_TRUE;
    return (RK_ERR_SUCCESS);
}

static VOID SerialClose_(VOID *contextPtr)
{
    MOCK_PORT *const mockPtr = contextPtr;
    mockPtr->txInterrupt = RK_FALSE;
    mockPtr->devicePtr = NULL;
}

static VOID TxIRQ_(VOID *contextPtr, RK_BOOL enabled)
{
    MOCK_PORT *const mockPtr = contextPtr;
    mockPtr->txInterrupt = enabled;
    if (enabled)
        mockPtr->txIdle = RK_FALSE;
}

static RK_BOOL TxIdle_(VOID const *contextPtr)
{
    MOCK_PORT const *const mockPtr = contextPtr;
    return (mockPtr->txIdle);
}

static RK_TTY_PORT_OPS const SerialOps_ = {
    SerialOpen_, SerialClose_, TxIRQ_, TxIdle_
};

static VOID CheckTTY_(VOID)
{
    RK_TTY tty;
    MOCK_PORT mock = {0};
    BYTE rxBuf[5] K_ALIGN(RK_WORD_SIZE);
    BYTE txBuf[3] K_ALIGN(RK_WORD_SIZE);
    RK_TTY_INIT const init = {
        &SerialOps_, &mock, rxBuf, sizeof(rxBuf), txBuf, sizeof(txBuf)
    };
    RK_TTY_LINE const line = {115200UL, RK_TTY_PARITY_NONE, 1U};
    Require_(kTTYInit(&tty, &init), "TTY init");
    RK_DEVICE *const devicePtr = &tty.device;
    Require_(kDevOpen(devicePtr, &line), "TTY open");
    Check_((RK_BOOL)(kDevOpen(devicePtr, &line) == RK_DEV_ERR_BUSY), "duplicate open");
    RK_DEVICE_NOTIFY notify = {Notify_, &mock};
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_SET_NOTIFY, &notify), "TTY callback");
    BYTE const inputBuf[] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U};
    BYTE outputBuf[8] = {0};
    Check_((RK_BOOL)(kDevRead(devicePtr, outputBuf, sizeof(outputBuf)) == 0L), "empty RX");
    Check_((RK_BOOL)(kTTYReceiveFromISR(&tty, inputBuf, 4UL) == 4UL), "RX interrupt");
    Check_((RK_BOOL)(kDevRead(devicePtr, outputBuf, 3UL) == 3L), "RX read");
    Check_((RK_BOOL)(kTTYReceiveFromISR(&tty, inputBuf + 4U, 4UL) == 4UL), "RX wrap");
    Check_((RK_BOOL)(kTTYReceiveFromISR(&tty, inputBuf, 1UL) == 0UL), "RX full");
    kTTYReportRxErrorFromISR(&tty, RK_TTY_ERROR_OVERRUN);
    Check_((RK_BOOL)(kDevRead(devicePtr, outputBuf + 3U, 5UL) == 5L), "RX drain");
    Check_((RK_BOOL)(memcmp(inputBuf, outputBuf, sizeof(inputBuf)) == 0), "RX ordering");
    RK_TTY_STATUS status;
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_GET_STATUS, &status), "TTY status");
    Check_((RK_BOOL)((status.rxDropped == 1UL) && (status.rxErrors == 1UL) &&
                     (status.rxErrorFlags == RK_TTY_ERROR_OVERRUN) &&
                     (mock.events == (RK_TTY_EVENT_RX_READY | RK_TTY_EVENT_RX_ERROR))),
           "RX status and events");
    irqTTYPtr = &tty;
    TriggerIRQ_();
    irqTTYPtr = NULL;
    Require_(kEventGet(RK_EVENT_1, RK_EVENT_ANY, NULL, RK_NO_WAIT), "TTY IRQ task event");
    Check_((RK_BOOL)(mock.isrNotifications == 1UL &&
                     kDevRead(devicePtr, outputBuf, 1UL) == 1L && outputBuf[0] == 0xA5U),
           "TTY hardware interrupt callback");

    Check_((RK_BOOL)(kDevWrite(devicePtr, inputBuf, sizeof(inputBuf)) == 3L), "short TX write");
    Check_(mock.txInterrupt, "TX kick");
    Check_((RK_BOOL)(kDevWrite(devicePtr, inputBuf + 3U, 1UL) == 0L), "full TX");
    Check_((RK_BOOL)(kDevClose(devicePtr) == RK_DEV_ERR_BUSY), "close queued TX");
    Check_(kTTYTransmitFromISR(&tty, outputBuf), "TX interrupt");
    Check_((RK_BOOL)((mock.events & RK_TTY_EVENT_TX_SPACE) != 0UL), "TX space event");
    Check_((RK_BOOL)(kDevWrite(devicePtr, inputBuf + 3U, 1UL) == 1L), "TX wrap");
    for (ULONG i = 1UL; i < 4UL; i++)
        Check_(kTTYTransmitFromISR(&tty, outputBuf + i), "TX drain");
    Check_((RK_BOOL)(memcmp(inputBuf, outputBuf, 4U) == 0), "TX ordering");
    Check_((RK_BOOL)(!mock.txInterrupt && !kTTYTransmitFromISR(&tty, outputBuf)), "TX empty IRQ");
    Check_((RK_BOOL)(kDevClose(devicePtr) == RK_DEV_ERR_BUSY), "close shifting TX");
    Check_((RK_BOOL)(kDevWrite(devicePtr, inputBuf, 1UL) == 1L && mock.txInterrupt), "TX rearm");
    Check_(kTTYTransmitFromISR(&tty, outputBuf), "TX final byte");
    mock.txIdle = RK_TRUE;
    Require_(kDevClose(devicePtr), "TTY close");
    Check_((RK_BOOL)(kDevRead(devicePtr, outputBuf, 1UL) == RK_ERR_OBJ_NOT_INIT), "closed read");
    Require_(kDevOpen(devicePtr, &line), "TTY reopen");
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_GET_STATUS, &status), "reopened status");
    Check_((RK_BOOL)(status.rxDropped == 0UL && status.rxErrors == 0UL && status.txIdle), "reopen reset");
    ULONG const notifications = mock.notifications;
    kTTYReceiveFromISR(&tty, inputBuf, 1UL);
    Check_((RK_BOOL)(mock.notifications == notifications), "close removes callback");
    Require_(kDevClose(devicePtr), "TTY final close");
}

static RK_ERR TimerConfigure_(VOID *contextPtr, RK_TIMER_DEVICE *timerPtr,
                              RK_TIMER_DEVICE_CONFIG const *configPtr, ULONG *actualPtr)
{
    MOCK_PORT *const mockPtr = contextPtr;
    if (configPtr->periodUs > 1000000UL)
        return (RK_ERR_INVALID_PARAM);
    mockPtr->devicePtr = &timerPtr->device;
    *actualPtr = configPtr->periodUs + 1UL;
    return (RK_ERR_SUCCESS);
}

static VOID TimerStart_(VOID *contextPtr)
{
    ((MOCK_PORT *)contextPtr)->running = RK_TRUE;
}

static VOID TimerStop_(VOID *contextPtr)
{
    ((MOCK_PORT *)contextPtr)->running = RK_FALSE;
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
    RK_DEVICE *const devicePtr = &timer.device;
    Require_(kDevOpen(devicePtr, &config), "timer open");
    RK_DEVICE_NOTIFY notify = {Notify_, &mock};
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_SET_NOTIFY, &notify), "timer callback");
    ULONG expirations = 0UL;
    Check_((RK_BOOL)(kDevRead(devicePtr, &expirations, sizeof(expirations)) == 0L), "timer empty");
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_START, NULL), "timer start");
    Check_(mock.running, "hardware running");
    Check_((RK_BOOL)(kDevWrite(devicePtr, &config, sizeof(config)) == RK_DEV_ERR_BUSY), "running config");
    irqTimerPtr = &timer;
    TriggerIRQ_();
    irqTimerPtr = NULL;
    Require_(kEventGet(RK_EVENT_1, RK_EVENT_ANY, NULL, RK_NO_WAIT), "timer IRQ task event");
    Check_((RK_BOOL)(mock.isrNotifications == 1UL), "timer hardware interrupt callback");
    kTimerDeviceExpiredFromISR(&timer);
    Check_((RK_BOOL)(kDevRead(devicePtr, &expirations, 1UL) == 0L), "short timer record");
    Check_((RK_BOOL)(kDevRead(devicePtr, &expirations, sizeof(expirations)) == (LONG)sizeof(expirations) && expirations == 2UL), "timer count");
    Check_((RK_BOOL)(mock.notifications == 2UL && mock.events == RK_TIMER_DEVICE_EVENT_EXPIRED), "timer event");
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_STOP, NULL), "timer stop");
    Check_((RK_BOOL)!mock.running, "hardware stopped");
    kTimerDeviceExpiredFromISR(&timer);
    Check_((RK_BOOL)(kDevRead(devicePtr, &expirations, sizeof(expirations)) == 0L), "stopped IRQ");
    config.periodUs = 2000UL;
    config.periodic = RK_FALSE;
    Check_((RK_BOOL)(kDevWrite(devicePtr, &config, sizeof(config)) == (LONG)sizeof(config)), "one-shot config");
    RK_TIMER_DEVICE_STATUS status;
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_GET_STATUS, &status), "timer status");
    Check_((RK_BOOL)(status.actualPeriodUs == 2001UL && !status.running), "timer actual period");
    config.periodUs = 2000000UL;
    Check_((RK_BOOL)(kDevWrite(devicePtr, &config, sizeof(config)) == RK_ERR_INVALID_PARAM), "unrepresentable timer period");
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_START, NULL), "one-shot start");
    mock.running = RK_FALSE; /* Hardware one-pulse mode. */
    kTimerDeviceExpiredFromISR(&timer);
    kTimerDeviceExpiredFromISR(&timer);
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_GET_STATUS, &status), "one-shot status");
    Check_((RK_BOOL)(!status.running && status.pending == 1UL && status.config.periodUs == 2000UL), "one-shot expiry");
    Require_(kDevClose(devicePtr), "timer close");
}

static RK_ERR WatchdogOpen_(VOID *contextPtr, RK_WATCHDOG_CONFIG const *configPtr,
                            ULONG *actualPtr, RK_BOOL *resetPtr)
{
    (void)contextPtr;
    *actualPtr = configPtr->timeoutMs + 1UL;
    *resetPtr = RK_TRUE;
    return (RK_ERR_SUCCESS);
}

static RK_ERR WatchdogStart_(VOID *contextPtr, RK_BOOL *runningPtr)
{
    MOCK_PORT *const mockPtr = contextPtr;
    *runningPtr = (RK_BOOL)(!mockPtr->failStart || mockPtr->armOnFailure);
    mockPtr->running = *runningPtr;
    return (mockPtr->failStart ? RK_DEV_ERR_IO : RK_ERR_SUCCESS);
}

static VOID WatchdogRefresh_(VOID *contextPtr)
{
    ((MOCK_PORT *)contextPtr)->refreshes++;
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
    RK_DEVICE *const devicePtr = &watchdog.device;
    Require_(kDevOpen(devicePtr, &config), "watchdog open");
    RK_WATCHDOG_STATUS status;
    Check_((RK_BOOL)(kDevRead(devicePtr, &status, sizeof(status)) == (LONG)sizeof(status)), "watchdog read");
    Check_((RK_BOOL)(!status.running && status.actualTimeoutMs == 2001UL && status.watchdogReset), "watchdog initial state");
    Require_(kDevClose(devicePtr), "watchdog close before start");
    Require_(kDevOpen(devicePtr, &config), "watchdog reopen");
    Check_((RK_BOOL)(kDevIoctl(devicePtr, RK_DEV_IOCTL_REFRESH, NULL) == RK_DEV_ERR_NOT_RUNNING), "refresh before start");
    mock.failStart = RK_TRUE;
    Check_((RK_BOOL)(kDevIoctl(devicePtr, RK_DEV_IOCTL_START, NULL) == RK_DEV_ERR_IO), "failed start");
    // cppcheck-suppress redundantAssignment
    mock.failStart = RK_FALSE;
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_START, NULL), "watchdog start retry");
    Check_((RK_BOOL)(mock.running && kDevClose(devicePtr) == RK_DEV_ERR_BUSY), "running close");
    BYTE token = 0U;
    Check_((RK_BOOL)(kDevWrite(devicePtr, &token, 1UL) == 1L), "watchdog write");
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_REFRESH, NULL), "watchdog refresh");
    Check_((RK_BOOL)(mock.refreshes == 2UL && kDevIoctl(devicePtr, RK_DEV_IOCTL_STOP, NULL) == RK_DEV_ERR_UNSUPPORTED), "watchdog refresh count and stop");
    Require_(kDevIoctl(devicePtr, RK_DEV_IOCTL_GET_STATUS, &status), "watchdog status");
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

VOID TestTask(VOID *argsPtr)
{
    (void)argsPtr;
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
