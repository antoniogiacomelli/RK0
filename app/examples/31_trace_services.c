/* SPDX-License-Identifier: Apache-2.0 */
/* A sensor pipeline for Trace Studio. Run:
 * make run-trace-demo PLATFORM=qemu TRACE_DEMO=services
 */
#include <kapi.h>
#include <stdio.h>

#ifndef RK_TRACE_SERVICES_STACK_WORDS
#define RK_TRACE_SERVICES_STACK_WORDS 256U
#endif
#define ROUNDS 3UL
#define SLOW_ROUND 2UL
#define CLOCK_PULSE RK_EVENT_1
#define CYCLE_PERIOD RK_MS_TO_TICKS(160UL)
#define CYCLE_BUDGET RK_MS_TO_TICKS(130UL)
#define CALL_TIMEOUT RK_MS_TO_TICKS(50UL)
#define ACK_TIMEOUT RK_MS_TO_TICKS(30UL)

RK_DECLARE_TASK(samplerHandle, SamplerTask, samplerStack, RK_TRACE_SERVICES_STACK_WORDS)
RK_DECLARE_TASK(controlHandle, ControlTask, controlStack, RK_TRACE_SERVICES_STACK_WORDS)
RK_DECLARE_TASK(monitorHandle, MonitorTask, monitorStack, RK_TRACE_SERVICES_STACK_WORDS)

static RK_SEMAPHORE sampleReady;
static RK_MUTEX sensor;
static RK_BARRIER cycle;
static RK_SLEEP_QUEUE ack;
static RK_CHANNEL convert;
static RK_CHANNEL probe;
static RK_MESG_ENDPOINT sender;
static RK_MESG_ENDPOINT inbox;
static RK_MEM_PARTITION scratch;
static ULONG scratchStorage[1] K_ALIGN(4);
static RK_MRM latest;
static RK_MRM_BUF latestBuffers[2];
static ULONG latestValues[2] K_ALIGN(4);
static RK_TIMER clockTimer;
static RK_TIMER audit;
static ULONG sensorValue;

RK_DECLARE_MESG_QUEUE(samples, sampleStorage, ULONG, 2U)
RK_DECLARE_MESG_POOL(reports, reportStorage, ULONG, 2U)
RK_DECLARE_BROADCAST_MESG(status, statusStorage, ULONG)

static VOID Park_(VOID)
{
    for (;;)
        (void)kSleep(RK_MS_TO_TICKS(1000UL));
}

static VOID Expect_(RK_ERR actual, RK_ERR expected, CHAR const *operation)
{
    if (actual != expected)
    {
        printf("TRACE SERVICES FAIL %s expected=%d actual=%d\r\n", operation, expected, actual);
        if (RK_RUNNING_HANDLE != NULL)
            Park_();
        for (;;) { RK_NOP }
    }
}

static VOID Check_(RK_BOOL condition, CHAR const *operation)
{
    Expect_(condition ? RK_ERR_SUCCESS : RK_ERR_ERROR, RK_ERR_SUCCESS, operation);
}

static VOID Require_(RK_ERR err, CHAR const *operation)
{
    Expect_(err, RK_ERR_SUCCESS, operation);
}

static VOID Delay_(RK_TICK milliseconds)
{
    Require_(kSleep(RK_MS_TO_TICKS(milliseconds)), "delay");
}

static VOID ClockPulse_(VOID *args)
{
    RK_UNUSEARGS
    Require_(kEventSet(samplerHandle, CLOCK_PULSE), "wake sampler");
}

static VOID AuditExpired_(VOID *args)
{
    RK_UNUSEARGS
    printf("Sensor pipeline audit timer expired\r\n");
}

static VOID Sample_(ULONG round)
{
    Require_(kMutexLock(&sensor, RK_WAIT_FOREVER), "reserve sensor");
    Require_(kSemaphorePost(&sampleReady), "signal sample");
    /* Control now waits on the mutex and donates its priority. */
    Delay_(20UL);

    ULONG *const reading = kMemPartitionAlloc(&scratch);
    Check_(reading != NULL, "allocate sample block");
    *reading = round;
    sensorValue = *reading;
    Require_(kMemPartitionFree(&scratch, reading), "return sample block");
    Require_(kMutexUnlock(&sensor), "release sensor");
}

static VOID SendSample_(ULONG round)
{
    Delay_(20UL);
    Require_(kMesgQueueSend(&samples, &round, RK_WAIT_FOREVER), "queue sample copy");

    Delay_(10UL);
    RK_MESG *report = NULL;
    Require_(kMesgAlloc(&reports, &report, RK_WAIT_FOREVER), "allocate report");
    *RK_MESG_PAYLOAD(report, ULONG) = round;
    Require_(kMesgSend(controlHandle, report), "transfer report ownership");
    Require_(kChannelSend(&probe, &round, sizeof(round), RK_WAIT_FOREVER), "send monitor probe");
}

static VOID Convert_(ULONG round)
{
    RK_CHANNEL_CALL_DATA call = {0};
    ULONG request = 0UL;
    Require_(kChannelAccept(&convert, &call, &request, sizeof(request), NULL,
                            RK_WAIT_FOREVER), "accept conversion");
    Check_(request == round, "conversion request");
    Delay_(round == SLOW_ROUND ? 100UL : 20UL);
    ULONG const result = request * 10UL;
    Require_(kChannelReply(&call, &result, sizeof(result)), "finish conversion");
}

static VOID Publish_(ULONG round)
{
    RK_MRM_BUF *const buffer = kMRMReserve(&latest);
    Check_(buffer != NULL, "reserve publication");
    Require_(kMRMPublish(&latest, buffer, &round), "publish latest sample");

    UINT receivers = 0U;
    Require_(kBroadcastMesgSendWaitN(&status, &round, 2U, RK_WAIT_FOREVER, &receivers),
             "broadcast status to Control and Monitor");
    Check_(receivers == 2U, "broadcast recipient count");

    if (round != SLOW_ROUND)
    {
        Delay_(20UL);
        Require_(kSleepQueueSignal(&ack), "wake acknowledgement waiter");
    }
    Require_(kBarrierWait(&cycle), "finish sample cycle");
}

VOID SamplerTask(VOID *args)
{
    RK_UNUSEARGS
    Require_(kMRMInit(&latest, latestBuffers, latestValues, 2U, 1UL), "initialise latest value");
    Require_(kTraceNameObject(&latest, "latest"), "name latest value");
    Require_(kTraceNameObject(&latest.mrmMem, "handles"), "name publication handle pool");
    Require_(kTraceNameObject(&latest.mrmDataMem, "values"), "name publication data pool");

    for (ULONG round = 1UL; round <= ROUNDS; ++round)
    {
        Require_(kEventGet(CLOCK_PULSE, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER), "wait for clock");
        RK_TICK release = kTickGet();
        Sample_(round);
        SendSample_(round);
        Convert_(round);
        Publish_(round);
        Expect_(kSleepUntil(&release, CYCLE_BUDGET),
                round == SLOW_ROUND ? RK_ERR_ELAPSED_PERIOD : RK_ERR_SUCCESS, "cycle budget");
    }

    Require_(kTimerCancel(&clockTimer), "stop sample clock");
    printf("TRACE SERVICES PASS\r\n");
    Park_();
}

VOID ControlTask(VOID *args)
{
    RK_UNUSEARGS
    for (ULONG round = 1UL; round <= ROUNDS; ++round)
    {
        Require_(kSemaphorePend(&sampleReady, RK_WAIT_FOREVER), "wait for sample");
        Require_(kMutexLock(&sensor, RK_WAIT_FOREVER), "read sensor");
        Check_(sensorValue == round, "shared sensor value");
        Require_(kMutexUnlock(&sensor), "release sensor reader");

        ULONG received = 0UL;
        Require_(kMesgQueueRecv(&samples, &received, RK_WAIT_FOREVER), "receive copied sample");
        Check_(received == round, "copied sample value");
        RK_MESG *report = NULL;
        Require_(kMesgWait(samplerHandle, &report, RK_WAIT_FOREVER), "receive owned report");
        Check_(*RK_MESG_PAYLOAD(report, ULONG) == round, "owned report value");
        Require_(kMesgFree(report), "return report to pool");

        ULONG result = 0UL;
        ULONG replyBytes = 0UL;
        RK_CHANNEL_ATTR call = {&round, sizeof(round), &result, sizeof(result), &replyBytes};
        Expect_(kChannelCall(&convert, &call, CALL_TIMEOUT),
                round == SLOW_ROUND ? RK_ERR_TIMEOUT : RK_ERR_SUCCESS, "request conversion");
        Check_(round == SLOW_ROUND ? (result == 0UL && replyBytes == 0UL)
                                  : (result == round * 10UL && replyBytes == sizeof(result)),
               "conversion reply");

        Require_(kBroadcastMesgRecv(&status, &received, RK_WAIT_FOREVER), "receive control status");
        Check_(received == round, "control status value");
        Expect_(kSleepQueueSleep(&ack, ACK_TIMEOUT),
                round == SLOW_ROUND ? RK_ERR_TIMEOUT : RK_ERR_SUCCESS, "wait for acknowledgement");
        Require_(kBarrierWait(&cycle), "control cycle complete");
    }
    Park_();
}

VOID MonitorTask(VOID *args)
{
    RK_UNUSEARGS
    for (ULONG round = 1UL; round <= ROUNDS; ++round)
    {
        ULONG received = 0UL;
        Require_(kChannelRecv(&probe, &received, sizeof(received), NULL, RK_WAIT_FOREVER),
                 "receive monitor probe");
        Check_(received == round, "monitor probe value");
        Require_(kBroadcastMesgRecv(&status, &received, RK_WAIT_FOREVER), "receive monitor status");
        Check_(received == round, "monitor status value");

        RK_MRM_BUF *const buffer = kMRMGet(&latest, &received);
        Check_(buffer != NULL && received == round, "latest published value");
        Require_(kMRMUnget(&latest, buffer), "return publication");
        Require_(kBarrierWait(&cycle), "monitor cycle complete");
    }
    Park_();
}

VOID kApplicationInit(VOID)
{
    Require_(kTraceInit(), "start trace console");
    Require_(kTaskInit(&controlHandle, ControlTask, RK_NO_ARGS, "Control",
                       controlStack, RK_TRACE_SERVICES_STACK_WORDS, 3U, RK_PREEMPT), "start Control");
    Require_(kTaskInit(&monitorHandle, MonitorTask, RK_NO_ARGS, "Monitor",
                       monitorStack, RK_TRACE_SERVICES_STACK_WORDS, 6U, RK_PREEMPT), "start Monitor");
    Require_(kTaskInit(&samplerHandle, SamplerTask, RK_NO_ARGS, "Sampler",
                       samplerStack, RK_TRACE_SERVICES_STACK_WORDS, 10U, RK_PREEMPT), "start Sampler");

    Require_(kSemaBinInit(&sampleReady, 0U, RK_WAIT_PRIORITY), "initialise sample semaphore");
    Require_(kMutexInit(&sensor, RK_PRIO_INHERITANCE, RK_NO_CEILING), "initialise sensor mutex");
    Require_(kBarrierInit(&cycle, 3U), "initialise cycle barrier");
    Require_(kSleepQueueInit(&ack, RK_WAIT_FIFO), "initialise acknowledgement queue");
    Require_(kMesgQueueInit(&samples, sampleStorage, 1UL, 2UL), "initialise sample queue");
    Require_(kChannelInit(&probe, &monitorHandle, SYNCH_SEND), "bind monitor channel");
    Require_(kChannelInit(&convert, &samplerHandle, SYNCH_INVOCATION), "bind conversion channel");
    Require_(kMesgEndpointInit(&sender, samplerHandle, RK_MESG_SEND_ONLY), "bind sender endpoint");
    Require_(kMesgEndpointInit(&inbox, controlHandle, RK_MESG_SEND_RECV), "bind Control inbox");
    Require_(kMesgPoolInit(&reports, reportStorage, sizeof(ULONG), 2UL, RK_MESG_PRIO_CEILING_NONE),
             "initialise report pool");
    Require_(kMemPartitionInit(&scratch, scratchStorage, sizeof(scratchStorage[0]), 1UL),
             "initialise scratch pool");
    Require_(kBroadcastMesgInit(&status, statusStorage, 1UL), "initialise status broadcast");
    Require_(kTimerInit(&clockTimer, 0UL, CYCLE_PERIOD, ClockPulse_, RK_NO_ARGS,
                       RK_TIMER_RELOAD), "start sample clock");
    Require_(kTimerInit(&audit, 0UL, RK_MS_TO_TICKS(300000UL), AuditExpired_, RK_NO_ARGS,
                       RK_TIMER_ONESHOT), "queue audit callout");

    Require_(kTraceNameObject(&sampleReady, "sample"), "name sample semaphore");
    Require_(kTraceNameObject(&sensor, "sensor"), "name sensor mutex");
    Require_(kTraceNameObject(&cycle, "cycle"), "name cycle barrier");
    Require_(kTraceNameObject(&ack, "ack"), "name acknowledgement queue");
    Require_(kTraceNameObject(&samples, "samples"), "name sample queue");
    Require_(kTraceNameObject(&probe, "probe"), "name monitor channel");
    Require_(kTraceNameObject(&convert, "convert"), "name conversion channel");
    Require_(kTraceNameObject(&sender, "sender"), "name sender endpoint");
    Require_(kTraceNameObject(&inbox, "inbox"), "name Control inbox");
    Require_(kTraceNameObject(&reports, "reports"), "name report pool");
    Require_(kTraceNameObject(&scratch, "scratch"), "name scratch pool");
    Require_(kTraceNameObject(&status, "status"), "name status broadcast");
    Require_(kTraceNameObject(&clockTimer, "clock"), "name sample clock");
    Require_(kTraceNameObject(&audit, "audit"), "name audit callout");
}

int main(void)
{
    (void)setvbuf(stdout, NULL, _IONBF, 0U);
    kCoreInit();
    kInit();
    return (0);
}
