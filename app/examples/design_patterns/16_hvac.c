/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "16_hvac"
#include "demo.h"

#define APPLY_CONTROL 0x30UL
#define SETPOINT_MILLI_C 24000UL
#define TEMP_VALID 1UL
#define OCC_VALID 2UL

typedef struct
{
    ULONG temperatureMilliC, occupied, valid;
    RK_TICK temperatureStamp, occupancyStamp;
} HVAC_INPUTS;

typedef struct
{
    ULONG instruction, setpointMilliC, currentMilliC, fanPercent;
    ULONG occupied, sequence, crc, reserved;
} HVAC_APDU;

typedef struct
{
    ULONG sequence, status, appliedFanPercent, crc;
} HVAC_REPLY;

DECLARE_TASK(TemperatureTask, temperatureTask)
DECLARE_TASK(OccupancyTask, occupancyTask)
DECLARE_TASK(SupervisorTask, supervisorTask)
DECLARE_TASK(ActuatorTask, actuatorTask)
static RK_MUTEX inputsMutex;
static HVAC_INPUTS inputs;
static RK_CHANNEL actuatorChannel;

static ULONG appliedFan, appliedCount, replies;
static ULONG ReadTemperatureMilliC(RK_TICK *stamp)
{
    *stamp = kTickGet();
    return 26000UL;
}
static ULONG ReadOccupancy(RK_TICK *stamp)
{
    *stamp = kTickGet();
    return 1UL;
}
static RK_BOOL HvacInputsFresh(HVAC_INPUTS const *s, RK_TICK now)
{
    return now - s->temperatureStamp <= 20U && now - s->occupancyStamp <= 25U;
}
static ULONG ComputeFanDemand(HVAC_INPUTS const *s, ULONG setpoint)
{
    return s->occupied && s->temperatureMilliC > setpoint
               ? (s->temperatureMilliC - setpoint) / 100UL
               : 0UL;
}
static ULONG CrcWords(ULONG const *words, UINT count)
{
    ULONG crc = 0xFFFFFFFFUL;
    for (UINT i = 0U; i < count; ++i)
    {
        crc ^= words[i];
        for (UINT bit = 0U; bit < 32U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1UL) ? 0xEDB88320UL : 0UL);
    }
    return ~crc;
}
static ULONG ControlRequestCrc(HVAC_APDU const *cmd)
{
    ULONG words[] = {cmd->instruction, cmd->setpointMilliC, cmd->currentMilliC, cmd->fanPercent,
                     cmd->occupied,    cmd->sequence,       cmd->reserved};
    return CrcWords(words, 7U);
}
static ULONG ControlResponseCrc(HVAC_REPLY const *reply)
{
    ULONG words[] = {reply->sequence, reply->status, reply->appliedFanPercent};
    return CrcWords(words, 3U);
}
static RK_BOOL ControlReplyValid(HVAC_REPLY const *reply)
{
    return reply->crc == ControlResponseCrc(reply);
}
static RK_BOOL ControlRequestValid(HVAC_APDU const *cmd)
{
    return cmd->instruction == APPLY_CONTROL && cmd->fanPercent <= 100UL &&
           cmd->crc == ControlRequestCrc(cmd);
}
static ULONG ApplyHvacCommand(HVAC_APDU const *cmd, ULONG *applied)
{
    DesignPattCheck(kTaskGetRunningHandle() == actuatorTaskHandle, "only actuator writes output");
    DesignPattCheck(kTaskGetPrio(actuatorTaskHandle) == 1U, "caller priority donated");
    appliedFan = cmd->fanPercent;
    *applied = appliedFan;
    ++appliedCount;
    DesignPattLog("tick=%lu actuator seq=%lu fan=%lu%% effective-prio=%u", kTickGet(), cmd->sequence,
            appliedFan, (unsigned)kTaskGetPrio(actuatorTaskHandle));
    return 0UL;
}
static ULONG InvalidControlRequestStatus(VOID)
{
    return 1UL;
}
static ULONG ReadAppliedFanDemand(VOID)
{
    return appliedFan;
}
static VOID RecordActuatorOutcome(HVAC_REPLY const *reply)
{
    DesignPattLog("tick=%lu supervisor reply seq=%lu status=%lu fan=%lu%%", kTickGet(), reply->sequence,
            reply->status, reply->appliedFanPercent);
    DesignPattCheck(reply->sequence == ++replies && reply->appliedFanPercent == 20UL &&
                  reply->status == 0UL && appliedCount == replies,
              "confirmed actuator outcome");
    if (replies == 3UL)
        DemoPass();
}
static VOID ReportActuatorCommunicationFault(VOID)
{
    DesignPattCheck(RK_FALSE, "channel communication");
}
static VOID ReportInvalidHvacInputs(VOID)
{
    DesignPattLog("tick=%lu waiting for valid HVAC inputs", kTickGet());
}

VOID TemperatureTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RK_TICK stamp;
        ULONG temperatureMilliC = ReadTemperatureMilliC(&stamp);
        kMutexLock(&inputsMutex, RK_WAIT_FOREVER);
        inputs.temperatureMilliC = temperatureMilliC;
        inputs.temperatureStamp = stamp;
        inputs.valid |= TEMP_VALID;
        kMutexUnlock(&inputsMutex);
        kSleepRelease(15U);
    }
}

VOID OccupancyTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RK_TICK stamp;
        ULONG occupied = ReadOccupancy(&stamp);
        kMutexLock(&inputsMutex, RK_WAIT_FOREVER);
        inputs.occupied = occupied;
        inputs.occupancyStamp = stamp;
        inputs.valid |= OCC_VALID;
        kMutexUnlock(&inputsMutex);
        kSleepRelease(20U);
    }
}

VOID SupervisorTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG sequence = 0UL;
    while (1)
    {
        DemoParkIfFinished();
        HVAC_INPUTS snapshot;
        kMutexLock(&inputsMutex, RK_WAIT_FOREVER);
        snapshot = inputs;
        kMutexUnlock(&inputsMutex);

        if (snapshot.valid == (TEMP_VALID | OCC_VALID) && HvacInputsFresh(&snapshot, kTickGet()))
        {
            HVAC_APDU apdu = {0};
            HVAC_REPLY reply = {0};
            ULONG replyBytes = 0UL;
            apdu.instruction = APPLY_CONTROL;
            apdu.setpointMilliC = SETPOINT_MILLI_C;
            apdu.currentMilliC = snapshot.temperatureMilliC;
            apdu.occupied = snapshot.occupied;
            apdu.sequence = ++sequence;
            apdu.fanPercent = ComputeFanDemand(&snapshot, SETPOINT_MILLI_C);
            apdu.crc = ControlRequestCrc(&apdu);
            RK_CHANNEL_ATTR call = {&apdu, sizeof apdu, &reply, sizeof reply, &replyBytes};

            RK_ERR err = kChannelCall(&actuatorChannel, &call, RK_WAIT_FOREVER);
            if (err == RK_ERR_SUCCESS && replyBytes == sizeof reply && reply.sequence == sequence &&
                ControlReplyValid(&reply))
            {
                RecordActuatorOutcome(&reply);
            }
            else
            {
                ReportActuatorCommunicationFault();
            }
        }
        else
        {
            ReportInvalidHvacInputs();
        }
        kSleepRelease(10U);
    }
}

VOID ActuatorTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RK_CHANNEL_CALL_DATA call;
        HVAC_APDU apdu;
        ULONG requestBytes = 0UL;
        HVAC_REPLY reply = {0};
        kChannelAccept(&actuatorChannel, &call, &apdu, sizeof apdu, &requestBytes, RK_WAIT_FOREVER);
        if (requestBytes == sizeof apdu)
        {
            reply.sequence = apdu.sequence;
        }
        if (requestBytes == sizeof apdu && ControlRequestValid(&apdu))
        {
            /* Only this task changes HVAC outputs. The driver reports outcome. */
            reply.status = ApplyHvacCommand(&apdu, &reply.appliedFanPercent);
        }
        else
        {
            reply.status = InvalidControlRequestStatus();
            reply.appliedFanPercent = ReadAppliedFanDemand();
        }
        reply.crc = ControlResponseCrc(&reply);
        kChannelReply(&call, &reply, sizeof reply);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(SupervisorTask, supervisorTask, 1U);
    INIT_TASK(TemperatureTask, temperatureTask, 3U);
    INIT_TASK(OccupancyTask, occupancyTask, 4U);
    INIT_TASK(ActuatorTask, actuatorTask, 8U);
    DesignPattRequire(kMutexInit(&inputsMutex, RK_PRIO_INHERITANCE, RK_NO_CEILING), "kMutexInit");
    DesignPattRequire(kChannelInit(&actuatorChannel, &actuatorTaskHandle, SYNCH_INVOCATION),
                "kChannelInit");
}
