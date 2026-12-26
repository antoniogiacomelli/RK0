/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "05_alarms"
#include "demo.h"

#define OVER_TEMP 1UL
#define LOW_PRESS 2UL
#define ALL_ALARMS (OVER_TEMP | LOW_PRESS)

typedef struct
{
    ULONG active, unacknowledged, generation;
} ALARM_STATE;

DECLARE_TASK(AlarmSensorTask, alarmSensorTask)
DECLARE_TASK(OperatorTask, operatorTask)
DECLARE_TASK(PanelTask, panelTask)
DECLARE_TASK(TelemetryTask, telemetryTask)
static RK_MUTEX alarmMutex;
static RK_SLEEP_QUEUE alarmChanged;
static ALARM_STATE alarms;

static ULONG ReadAlarmInputs(VOID)
{
    RK_TICK t = kTickGet();
    if (t >= 5U && t < 12U)
        return OVER_TEMP;
    if (t >= 25U && t < 40U)
        return LOW_PRESS;
    return 0UL;
}
static VOID WaitForOperatorAcknowledgement(ULONG *selected, ULONG *observed)
{
    static UINT request;
    if (request == 0U)
    {
        kSleep(15U);
        *selected = OVER_TEMP;
    }
    else if (request == 1U)
    {
        kSleep(15U);
        *selected = LOW_PRESS;
    }
    else
        DemoPark();
    ++request;
    DesignPattRequire(kMutexLock(&alarmMutex, RK_WAIT_FOREVER), "read HMI generation");
    *observed = alarms.generation;
    DesignPattRequire(kMutexUnlock(&alarmMutex), "release HMI generation");
    DesignPattLog("operator acknowledge=%lu generation=%lu", *selected, *observed);
}
static ULONG panelGeneration;
static VOID RenderAlarmPanel(ALARM_STATE const *state)
{
    panelGeneration = state->generation;
    DesignPattLog("panel gen=%lu active=%lu unack=%lu", state->generation, state->active,
            state->unacknowledged);
}
static VOID ReportAlarmState(ALARM_STATE const *state)
{
    DesignPattLog("telemetry gen=%lu active=%lu unack=%lu", state->generation, state->active,
            state->unacknowledged);
    DesignPattCheck(panelGeneration == state->generation, "both readers observe state");
    if (state->generation == 3UL)
        DesignPattCheck(state->active == 0UL && state->unacknowledged == OVER_TEMP,
                  "cleared condition remains latched");
    if (state->generation == 6UL)
    {
        DesignPattCheck(state->active == LOW_PRESS && state->unacknowledged == 0UL,
                  "ack preserves active condition");
        DemoPass();
    }
}

static VOID UpdatePhysical_(ULONG present)
{
    kMutexLock(&alarmMutex, RK_WAIT_FOREVER);
    ULONG rising = present & ~alarms.active;
    if (present != alarms.active)
    {
        alarms.active = present;
        alarms.unacknowledged |= rising;
        ++alarms.generation;
        kCondVarBroadcast(&alarmChanged);
    }
    kMutexUnlock(&alarmMutex);
}

static VOID Acknowledge_(ULONG selected, ULONG observedGeneration)
{
    kMutexLock(&alarmMutex, RK_WAIT_FOREVER);
    /* Do not acknowledge a later alarm using an obsolete display snapshot. */
    if (alarms.generation == observedGeneration && (alarms.unacknowledged & selected))
    {
        alarms.unacknowledged &= ~selected;
        ++alarms.generation;
        kCondVarBroadcast(&alarmChanged);
    }
    kMutexUnlock(&alarmMutex);
}

static VOID Observe_(ULONG *seenPtr, ALARM_STATE *snapshotPtr)
{
    kMutexLock(&alarmMutex, RK_WAIT_FOREVER);
    while (*seenPtr == alarms.generation)
    {
        kCondVarWait(&alarmChanged, &alarmMutex, RK_WAIT_FOREVER);
    }
    *snapshotPtr = alarms;
    *seenPtr = alarms.generation;
    kMutexUnlock(&alarmMutex);
}

VOID AlarmSensorTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        UpdatePhysical_(ReadAlarmInputs() & ALL_ALARMS);
        kSleepRelease(1U);
    }
}

VOID OperatorTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        /* HMI supplies the selected bits and snapshot generation it showed. */
        ULONG selected, observedGeneration;
        WaitForOperatorAcknowledgement(&selected, &observedGeneration);
        Acknowledge_(selected, observedGeneration);
    }
}

VOID PanelTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG seen = 0UL;
    while (1)
    {
        DemoParkIfFinished();
        ALARM_STATE snapshot;
        Observe_(&seen, &snapshot);
        RenderAlarmPanel(&snapshot);
    }
}

VOID TelemetryTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG seen = 0UL;
    while (1)
    {
        DemoParkIfFinished();
        ALARM_STATE snapshot;
        Observe_(&seen, &snapshot);
        ReportAlarmState(&snapshot);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(AlarmSensorTask, alarmSensorTask, 2U);
    INIT_TASK(OperatorTask, operatorTask, 5U);
    INIT_TASK(PanelTask, panelTask, 6U);
    INIT_TASK(TelemetryTask, telemetryTask, 10U);
    alarms.generation = 1UL; /* every observer receives initial state */
    DesignPattRequire(kCondVarInit(&alarmChanged, &alarmMutex), "kCondVarInit");
    /* This RK0 initialiser also initialises the priority-inheriting mutex. */
}
