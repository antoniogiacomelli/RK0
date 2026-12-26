/* Shared instrumentation for the STM32F103RB interaction demos. */
#ifndef RK_DESIGN_PATTERNS_H
#define RK_DESIGN_PATTERNS_H
#include <kapi.h>
#include <qemu_uart.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#define STACKSIZE 384U
#define DECLARE_TASK(entry, name) RK_DECLARE_TASK(name##Handle, entry, name##Stack, STACKSIZE)
#define INIT_TASK(entry, name, priority)                                                           \
    DesignPattRequire(kTaskInit(&name##Handle, entry, RK_NO_ARGS, #entry, name##Stack, STACKSIZE,        \
                          priority, RK_PREEMPT),                                                   \
                #entry)

static volatile RK_BOOL demoFinished;

/* Keep one whole log line contiguous between competing tasks. */
static inline VOID DesignPattLog(CHAR const *format, ...)
{
    CHAR line[160];
    va_list args;
    va_start(args, format);
    (void)vsnprintf(line, sizeof line, format, args);
    va_end(args);
    RK_CR_AREA
    RK_CR_ENTER
    if (!demoFinished)
    {
        kPuts(line);
        kPuts("\r\n");
    }
    RK_CR_EXIT
}

static inline VOID DesignPattCheck(RK_BOOL condition, CHAR const *description)
{
    if (!condition)
    {
        DesignPattLog("FAIL: %s", description);
        demoFinished = RK_TRUE;
        while (1)
        {
        }
    }
}

static inline VOID DesignPattRequire(RK_ERR err, CHAR const *operation)
{
    if (err != RK_ERR_SUCCESS)
    {
        DesignPattLog("ERROR: %s returned %d", operation, (int)err);
        DesignPattCheck(RK_FALSE, operation);
    }
}

static inline VOID DemoPass(VOID)
{
    RK_CR_AREA
    RK_CR_ENTER
    if (!demoFinished)
    {
        kPuts("PASS\r\n");
        demoFinished = RK_TRUE;
    }
    RK_CR_EXIT
}

static inline VOID DemoPark(VOID)
{
    while (1)
    {
        kSleep(1000U);
    }
}

static inline VOID DemoParkIfFinished(VOID)
{
    if (demoFinished)
        DemoPark();
}

int main(VOID)
{
    kCoreInit();
    DesignPattLog("RK0 interaction design | %s | 100 Hz", DEMO_NAME);
    kInit();
    return 0;
}
#endif
