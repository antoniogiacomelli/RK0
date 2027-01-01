/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "03a_sensor_average"
#include "demo.h"
#include "demo_timer.h"

#define N_SENSORS 4U
#define WINDOW_SIZE 10U
#define N_BLOCKS 16U
#define TEMPERATURE 0U
#define HUMIDITY 1U
#define CO2 2U
#define AIRFLOW 3U

typedef struct
{
    ULONG sensorId, sequence, value;
    RK_TICK stamp;
} SENSOR_SAMPLE;

typedef struct
{
    ULONG lastSequence, count, sum;
    RK_TICK lastStamp;
} SENSOR_WINDOW;

DECLARE_TASK(ForwardTask, forwardTask)
DECLARE_TASK(AverageTask, averageTask)
static RK_MAILBOX rawBox;
static ULONG rawStorage[4];
static RK_MESG_ENDPOINT forwardEndpoint, averageEndpoint;
RK_DECLARE_MESG_POOL(samplePool, sampleStorage, SENSOR_SAMPLE, N_BLOCKS)

static ULONG sequence[N_SENSORS];
static volatile ULONG interruptDrops, poolDrops;
static SENSOR_WINDOW windows[N_SENSORS];

/* Driver returns a completed sensor conversion; never performs a slow
   blocking I/O transaction from the interrupt. */
VOID SensorCapture_IRQHandler(VOID);
static ULONG sampleIndex, publishedMask, gapCount;
static RK_BOOL ReadCompletedSensorSample(ULONG *id, ULONG *value, RK_TICK *stamp)
{
    *id = sampleIndex++ % N_SENSORS;
    *value = 1000UL * (*id + 1UL) + sequence[*id] + 1UL;
    *stamp = kTickGet();
    return RK_TRUE;
}
static VOID CaptureFixture(VOID)
{
    SensorCapture_IRQHandler();
    /* Two additional conversions before the forwarding task can run. */
    if (sampleIndex == 17UL)
    {
        SensorCapture_IRQHandler();
        SensorCapture_IRQHandler();
    }
}
static VOID EnableSensorCaptureInterrupt(VOID)
{
    DemoStartTimer(20000UL, CaptureFixture);
}
static RK_BOOL SensorValueValid(ULONG id, ULONG value)
{
    return value >= 1000UL * (id + 1UL) && value < 1000UL * (id + 2UL);
}
static VOID ReportSensorSequenceGap(ULONG sensor)
{
    ++gapCount;
    DesignPattLog("sensor=%lu sequence gap; restart window", sensor);
}
static VOID ReportInvalidSensorValue(ULONG sensor)
{
    DesignPattLog("invalid sensor=%lu", sensor);
    DesignPattCheck(RK_FALSE, "invalid value");
}
static VOID PublishSensorAverage(ULONG sensor, ULONG mean, RK_TICK stamp)
{
    ULONG expected = 1000UL * (sensor + 1UL) + windows[sensor].lastSequence - 5UL;
    DesignPattCheck(mean == expected, "contiguous ten-sample mean");
    DesignPattLog("sensor=%lu mean=%lu last-seq=%lu tick=%lu", sensor, mean, windows[sensor].lastSequence,
            stamp);
    publishedMask |= 1UL << sensor;
    if (publishedMask == 15UL)
    {
        DesignPattLog("interrupt-drops=%lu pool-drops=%lu gaps=%lu", interruptDrops, poolDrops, gapCount);
        DesignPattCheck(interruptDrops != 0UL && gapCount != 0UL && poolDrops == 0UL,
                  "accounted ISR loss");
        DemoPass();
    }
}

VOID SensorCapture_IRQHandler(VOID)
{
    SENSOR_SAMPLE sample;
    if (ReadCompletedSensorSample(&sample.sensorId, &sample.value, &sample.stamp) &&
        sample.sensorId < N_SENSORS)
    {
        sample.sequence = ++sequence[sample.sensorId];
        if (kMailboxSend(&rawBox, &sample, RK_NO_WAIT) != RK_ERR_SUCCESS)
        {
            ++interruptDrops;
        }
    }
}

VOID ForwardTask(VOID *argsPtr)
{
    (void)argsPtr;
    EnableSensorCaptureInterrupt();
    while (1)
    {
        DemoParkIfFinished();
        SENSOR_SAMPLE sample;
        kMailboxRecv(&rawBox, &sample, RK_WAIT_FOREVER);
        RK_MESG *mesgPtr = NULL;
        if (kMesgAlloc(&samplePool, &mesgPtr, RK_NO_WAIT) != RK_ERR_SUCCESS)
        {
            ++poolDrops;
            continue;
        }
        *RK_MESG_PAYLOAD(mesgPtr, SENSOR_SAMPLE) = sample;
        if (kMesgSend(averageTaskHandle, mesgPtr) != RK_ERR_SUCCESS)
        {
            kMesgFree(mesgPtr);
            ++poolDrops;
        }
    }
}

static VOID Accumulate_(SENSOR_SAMPLE const *samplePtr)
{
    SENSOR_WINDOW *windowPtr = &windows[samplePtr->sensorId];
    if (samplePtr->sequence != windowPtr->lastSequence + 1UL)
    {
        windowPtr->count = 0UL;
        windowPtr->sum = 0UL;
        ReportSensorSequenceGap(samplePtr->sensorId);
    }
    windowPtr->lastSequence = samplePtr->sequence;
    windowPtr->lastStamp = samplePtr->stamp;
    /* Board validation restricts value range so ten values fit in ULONG. */
    if (!SensorValueValid(samplePtr->sensorId, samplePtr->value))
    {
        windowPtr->count = 0UL;
        windowPtr->sum = 0UL;
        ReportInvalidSensorValue(samplePtr->sensorId);
        return;
    }
    windowPtr->sum += samplePtr->value;
    if (++windowPtr->count == WINDOW_SIZE)
    {
        PublishSensorAverage(samplePtr->sensorId, windowPtr->sum / WINDOW_SIZE,
                             windowPtr->lastStamp);
        windowPtr->count = 0UL;
        windowPtr->sum = 0UL;
    }
}

VOID AverageTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RK_MESG *mesgPtr = NULL;
        kMesgWait(forwardTaskHandle, &mesgPtr, RK_WAIT_FOREVER);
        SENSOR_SAMPLE sample = *RK_MESG_PAYLOAD(mesgPtr, SENSOR_SAMPLE);
        kMesgFree(mesgPtr);
        Accumulate_(&sample);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(ForwardTask, forwardTask, 3U);
    INIT_TASK(AverageTask, averageTask, 7U);
    DesignPattRequire(kMailboxInit(&rawBox, rawStorage, 4U, forwardTaskHandle), "kMailboxInit");
    DesignPattRequire(kMesgEndpointInit(&forwardEndpoint, forwardTaskHandle, RK_MESG_SEND_ONLY),
                "kMesgEndpointInit");
    DesignPattRequire(kMesgEndpointInit(&averageEndpoint, averageTaskHandle, RK_MESG_SEND_RECV),
                "kMesgEndpointInit");
    DesignPattRequire(kMesgPoolInit(&samplePool, &sampleStorage, sizeof(SENSOR_SAMPLE), N_BLOCKS,
                              RK_MESG_PRIO_CEILING_NONE),
                "kMesgPoolInit");
}
