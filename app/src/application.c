/* SPDX-License-Identifier: Apache-2.0 */
/* Generate RK0 trace frames with named objects, priority inheritance,
 * and periodic overruns. Run with make run-trace-demo PLATFORM=qemu.
 */
#include <kapi.h>
#include <stdio.h>

#define STACKSIZE 192U
#define ROUNDS 8U
#define DRIVE_PRIO 12U
#define CONTROL_PRIO 3U
#define PERIOD RK_MS_TO_TICKS(80UL)
#define FAST_SAMPLE RK_MS_TO_TICKS(20UL)
#define SLOW_SAMPLE RK_MS_TO_TICKS(120UL)

RK_DECLARE_TASK(driveHandle, DriveTask, driveStack, STACKSIZE)
RK_DECLARE_TASK(controlHandle, ControlTask, controlStack, STACKSIZE)

static RK_MUTEX driveMutex;
static RK_SEMAPHORE sampleReady;
static UINT sample;

static VOID Park_(VOID)
{
    while (1)
    {
        kSleep(RK_MS_TO_TICKS(1000UL));

    }
}

static VOID Expect_(RK_ERR const actual, RK_ERR const expected,
                     CHAR const *const operation)
{
    if (actual != expected)
    {
        printf("TRACE DEMO FAIL %s expected=%d actual=%d\r\n",
               operation, expected, actual);
        while (1) { }
    }
}

VOID kApplicationInit(VOID)
{
    Expect_(kTraceInit(), RK_ERR_SUCCESS, "start trace task");
    Expect_(kMutexInit(&driveMutex, RK_PRIO_INHERITANCE, RK_NO_CEILING),
            RK_ERR_SUCCESS, "initialize drive mutex");
    Expect_(kTraceNameObject(&driveMutex, "drive"), RK_ERR_SUCCESS, "name mutex");
    Expect_(kSemaBinInit(&sampleReady, 0U, RK_WAIT_PRIORITY),
            RK_ERR_SUCCESS, "initialize sample semaphore");
    Expect_(kTraceNameObject(&sampleReady, "sample"), RK_ERR_SUCCESS, "name semaphore");

    Expect_(kTaskInit(&driveHandle, DriveTask, RK_NO_ARGS, "Drive", driveStack,
                      STACKSIZE, DRIVE_PRIO, RK_PREEMPT), RK_ERR_SUCCESS, "start Drive");
    Expect_(kTaskInit(&controlHandle, ControlTask, RK_NO_ARGS, "Control", controlStack,
                      STACKSIZE, CONTROL_PRIO, RK_PREEMPT), RK_ERR_SUCCESS, "start Control");
}

VOID DriveTask(VOID *args)
{
    RK_UNUSEARGS
    for (UINT round = 1U; round <= ROUNDS; round++)
    {
        RK_TICK release = kTickGet();
        RK_BOOL const slow = (round % 2U == 0U) ? RK_TRUE : RK_FALSE;

        Expect_(kMutexLock(&driveMutex, RK_WAIT_FOREVER), RK_ERR_SUCCESS, "Drive lock");
        sample = round;
        /* Control preempts Drive and then blocks on the mutex, donating priority. */
        Expect_(kSemaphorePost(&sampleReady), RK_ERR_SUCCESS, "post sample");
        Expect_(kSleep((slow == RK_TRUE) ? SLOW_SAMPLE : FAST_SAMPLE),
                RK_ERR_SUCCESS, "simulate sample processing latency");
        Expect_(kMutexUnlock(&driveMutex), RK_ERR_SUCCESS, "Drive unlock");

        /* Each round starts a fresh period. Slow rounds cross its deadline. */
        Expect_(kSleepUntil(&release, PERIOD),
                (slow == RK_TRUE) ? RK_ERR_ELAPSED_PERIOD : RK_ERR_SUCCESS,
                "sample period");
        if (slow == RK_TRUE)
            Expect_(kSleep(FAST_SAMPLE), RK_ERR_SUCCESS, "pace next sample");
    }

    /* Allow the overflow backlog to drain over a 115200-baud serial link. */
    Expect_(kSleep(RK_MS_TO_TICKS(250UL)), RK_ERR_SUCCESS, "drain trace output");
    printf("\r\nTRACE DEMO PASS\r\n");
    Park_();
}

VOID ControlTask(VOID *args)
{
    RK_UNUSEARGS
    for (UINT expected = 1U; expected <= ROUNDS; expected++)
    {
        Expect_(kSemaphorePend(&sampleReady, RK_WAIT_FOREVER), RK_ERR_SUCCESS, "pend sample");
        Expect_(kMutexLock(&driveMutex, RK_WAIT_FOREVER), RK_ERR_SUCCESS, "Control lock");
        if (sample != expected)
        {
            printf("TRACE DEMO FAIL sample expected=%u actual=%u\r\n", expected, sample);
            Park_();
        }
        Expect_(kMutexUnlock(&driveMutex), RK_ERR_SUCCESS, "Control unlock");
    }
    Park_();
}

int main(void)
{
    /* Trace prompts have no trailing newline. */
    (void)setvbuf(stdout, NULL, _IONBF, 0U);
    kCoreInit();
    kInit();
    return (0);
}
