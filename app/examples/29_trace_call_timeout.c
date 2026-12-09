/* SPDX-License-Identifier: Apache-2.0 */
/* A client times out while the server completes a simulated conversion.
 * Run with make run-trace-demo PLATFORM=qemu TRACE_DEMO=call-timeout.
 */
#include <kapi.h>
#include <stdio.h>

#define STACKSIZE 192U
#define CLIENT_PRIO 3U
#define SERVER_PRIO 9U
#define CALL_TIMEOUT RK_MS_TO_TICKS(80UL)
#define SLOW_CONVERSION RK_MS_TO_TICKS(250UL)
#define FAST_CONVERSION RK_MS_TO_TICKS(40UL)
#define RETRY_PAUSE RK_MS_TO_TICKS(100UL)
#define SAMPLE_READY RK_EVENT_1
#define SAMPLE_SLOW 0UL
#define SAMPLE_FAST 1UL
#define SAMPLE_VALUE 240UL

RK_DECLARE_TASK(clientHandle, ClientTask, clientStack, STACKSIZE)
RK_DECLARE_TASK(serverHandle, ServerTask, serverStack, STACKSIZE)

static RK_CHANNEL sensor;
static RK_TIMER slowTimer;
static RK_TIMER fastTimer;

static VOID Park_(VOID)
{
    while (1)
        (void)kSleep(RK_MS_TO_TICKS(1000UL));
}

static VOID Expect_(RK_ERR const actual, RK_ERR const expected,
                     CHAR const *const operation)
{
    if (actual != expected)
    {
        printf("\r\nTRACE CALL FAIL %s expected=%d actual=%d\r\n",
               operation, expected, actual);
        Park_();
    }
}

/* The timer callout runs in PostProc and signals conversion completion. */
static VOID ConversionReady_(VOID *args)
{
    RK_UNUSEARGS
    Expect_(kEventSet(serverHandle, SAMPLE_READY), RK_ERR_SUCCESS,
            "signal sample ready");
}

VOID ServerTask(VOID *args)
{
    RK_UNUSEARGS
    for (UINT i = 0U; i < 2U; ++i)
    {
        RK_CHANNEL_CALL_DATA call = {0};
        ULONG request;
        Expect_(kChannelAccept(&sensor, &call, &request, sizeof(request), NULL,
                               RK_WAIT_FOREVER),
                RK_ERR_SUCCESS, "accept sample request");

        RK_BOOL const slow = (RK_BOOL)(request == SAMPLE_SLOW);
        RK_TIMER *const timer = slow ? &slowTimer : &fastTimer;
        Expect_(kTimerInit(timer, 0UL, slow ? SLOW_CONVERSION : FAST_CONVERSION,
                           ConversionReady_, RK_NO_ARGS, RK_TIMER_ONESHOT),
                RK_ERR_SUCCESS, "start conversion");
        Expect_(kTraceNameObject(timer, slow ? "slow" : "fast"),
                RK_ERR_SUCCESS, "name conversion timer");

        Expect_(kEventGet(SAMPLE_READY, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER),
                RK_ERR_SUCCESS, "wait for conversion");

        /* If the caller timed out, this closes the call without copying the sample. */
        ULONG const sample = SAMPLE_VALUE;
        Expect_(kChannelReply(&call, &sample, sizeof(sample)), RK_ERR_SUCCESS,
                "complete sample call");
    }
    Park_();
}

VOID ClientTask(VOID *args)
{
    RK_UNUSEARGS
    ULONG request = SAMPLE_SLOW;
    ULONG sample = 0UL;
    ULONG replyBytes = 0UL;
    RK_CHANNEL_ATTR attr = {&request, sizeof(request), &sample,
                            sizeof(sample), &replyBytes};

    Expect_(kChannelCall(&sensor, &attr, CALL_TIMEOUT), RK_ERR_TIMEOUT,
            "slow sample deadline");
    request = SAMPLE_FAST;
    Expect_(kSleep(RETRY_PAUSE), RK_ERR_SUCCESS, "pause before trying again");
    Expect_(kChannelCall(&sensor, &attr, CALL_TIMEOUT), RK_ERR_CHANNEL_BUSY,
            "slow call still holds the channel");

    Expect_(kSleep(RETRY_PAUSE), RK_ERR_SUCCESS, "give the slow call time to close");
    if ((replyBytes != 0UL) || (sample != 0UL))
    {
        printf("\r\nTRACE CALL FAIL expired call changed the reply\r\n");
        Park_();
    }

    Expect_(kChannelCall(&sensor, &attr, CALL_TIMEOUT), RK_ERR_SUCCESS,
            "fast sample deadline");
    if ((replyBytes != sizeof(sample)) || (sample != SAMPLE_VALUE))
    {
        printf("\r\nTRACE CALL FAIL fast sample reply\r\n");
        Park_();
    }

    printf("\r\nTRACE CALL PASS\r\n");
    Park_();
}

VOID kApplicationInit(VOID)
{
    Expect_(kTraceInit(), RK_ERR_SUCCESS, "start Trace Studio console");
    Expect_(kTaskInit(&serverHandle, ServerTask, RK_NO_ARGS, "Server",
                      serverStack, STACKSIZE, SERVER_PRIO, RK_PREEMPT),
            RK_ERR_SUCCESS, "start Server");
    Expect_(kTaskInit(&clientHandle, ClientTask, RK_NO_ARGS, "Client",
                      clientStack, STACKSIZE, CLIENT_PRIO, RK_PREEMPT),
            RK_ERR_SUCCESS, "start Client");
    Expect_(kChannelInit(&sensor, &serverHandle, SYNCH_INVOCATION),
            RK_ERR_SUCCESS, "bind sensor channel");
    Expect_(kTraceNameObject(&sensor, "sensor"), RK_ERR_SUCCESS,
            "name sensor channel");
}

int main(void)
{
    (void)setvbuf(stdout, NULL, _IONBF, 0U);
    kCoreInit();
    kInit();
    return (0);
}
