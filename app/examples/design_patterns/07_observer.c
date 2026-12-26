/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "07_observer"
#include "demo.h"

#define THRESHOLD_REACHED 1UL
typedef VOID (*OBSERVER)(ULONG temperatureMilliC);

DECLARE_TASK(MonitorTask, monitorTask)
DECLARE_TASK(DiagnosticTask, diagnosticTask)
static RK_MUTEX registryMutex;
static OBSERVER observerPtr;
static ULONG diagnosticTemperature;

static ULONG normalCount, recorded;
static ULONG ReadTemperatureMilliC(VOID)
{
    return (kTickGet() / 10UL) % 2UL ? 31000UL : 24000UL;
}
static RK_BOOL AboveDiagnosticThreshold(ULONG value)
{
    return value >= 30000UL;
}
static VOID RunNormalTemperatureMonitoring(ULONG temperature)
{
    ++normalCount;
    DesignPattLog("tick=%lu monitor=%lu mC", kTickGet(), temperature);
}
static VOID WaitForDiagnosticTestRequest(VOID)
{
    if (recorded == 0UL)
        kSleep(1U);
    else if (recorded == 1UL)
        kSleep(30U);
    else
        DemoPark();
    DesignPattLog("tick=%lu diagnostic subscribed", kTickGet());
}
static VOID RecordThresholdObservation(ULONG value)
{
    DesignPattLog("tick=%lu diagnostic observation=%lu mC", kTickGet(), value);
    DesignPattCheck(value == 31000UL && observerPtr == NULL, "one-shot unregister");
    if (++recorded == 2UL)
    {
        DesignPattCheck(normalCount > 8UL, "normal monitoring continues");
        DemoPass();
    }
}

static VOID Subscribe_(OBSERVER callbackPtr)
{
    kMutexLock(&registryMutex, RK_WAIT_FOREVER);
    observerPtr = callbackPtr;
    kMutexUnlock(&registryMutex);
}

static VOID ThresholdObserver_(ULONG temperatureMilliC)
{
    diagnosticTemperature = temperatureMilliC;
    Subscribe_(NULL); /* static one-shot observer, selected outside lock */
    kEventSet(diagnosticTaskHandle, THRESHOLD_REACHED);
}

static VOID Notify_(ULONG temperatureMilliC)
{
    kMutexLock(&registryMutex, RK_WAIT_FOREVER);
    OBSERVER selectedPtr = observerPtr;
    kMutexUnlock(&registryMutex);
    if (selectedPtr != NULL)
    {
        selectedPtr(temperatureMilliC);
    }
}

VOID MonitorTask(VOID *argsPtr)
{
    (void)argsPtr;
    RK_BOOL wasAbove = RK_FALSE;
    while (1)
    {
        DemoParkIfFinished();
        ULONG temperatureMilliC = ReadTemperatureMilliC();
        RK_BOOL above = AboveDiagnosticThreshold(temperatureMilliC);
        if (above && !wasAbove)
        {
            Notify_(temperatureMilliC);
        }
        wasAbove = above;
        RunNormalTemperatureMonitoring(temperatureMilliC);
        kSleepRelease(5U);
    }
}

VOID DiagnosticTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        WaitForDiagnosticTestRequest();
        Subscribe_(ThresholdObserver_);
        kEventGet(THRESHOLD_REACHED, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
        RecordThresholdObservation(diagnosticTemperature);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(MonitorTask, monitorTask, 4U);
    INIT_TASK(DiagnosticTask, diagnosticTask, 9U);
    DesignPattRequire(kMutexInit(&registryMutex, RK_PRIO_INHERITANCE, RK_NO_CEILING), "kMutexInit");
    observerPtr = NULL;
}
