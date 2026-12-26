/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "02_process_display"
#include "demo.h"

typedef struct
{
    ULONG pressurePa;
    RK_TICK stamp;
} PRESSURE_READING;

DECLARE_TASK(PressureTask, pressureTask)
DECLARE_TASK(DisplayTask, displayTask)
static RK_MAILBOX pressureBox;
static ULONG pressureStorage[2];

static ULONG displays, previous;
static ULONG ReadPressurePa(RK_TICK *stamp)
{
    *stamp = kTickGet();
    return 100000UL + 10UL * *stamp;
}
static VOID DrawPressure(ULONG pressure)
{
    ULONG age = kTickGet() - (pressure - 100000UL) / 10UL;
    DesignPattCheck(age <= 2UL, "latest pressure at display release");
    DesignPattLog("tick=%lu draw=%lu Pa age=%lu ticks", kTickGet(), pressure, age);
    DesignPattCheck(displays == 0UL || pressure > previous, "increasing pressure");
    previous = pressure;
    if (++displays == 1UL)
    {
        DesignPattLog("display busy for 27 ticks");
        kSleep(27U);
    }
    if (displays == 4UL)
        DemoPass();
}
static VOID DrawPressureUnavailable(VOID)
{
    DesignPattCheck(RK_FALSE, "pressure unavailable");
}

VOID PressureTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        PRESSURE_READING reading;
        reading.pressurePa = ReadPressurePa(&reading.stamp);
        kMailboxOverwrite(&pressureBox, &reading);
        kSleepRelease(2U);
    }
}

VOID DisplayTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        PRESSURE_READING reading;
        if (kMailboxPeek(&pressureBox, &reading) == RK_ERR_SUCCESS &&
            (RK_TICK)(kTickGet() - reading.stamp) <= 25U)
        {
            DrawPressure(reading.pressurePa);
        }
        else
        {
            DrawPressureUnavailable();
        }
        kSleepRelease(10U);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(PressureTask, pressureTask, 3U);
    INIT_TASK(DisplayTask, displayTask, 10U);
    DesignPattRequire(kMailboxInit(&pressureBox, pressureStorage, 2U, displayTaskHandle),
                      "kMailboxInit");
}
