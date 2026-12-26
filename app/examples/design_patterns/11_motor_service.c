/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "11_motor_service"
#include "demo.h"

#define SPEED_CHANGED 1UL
#define CALIB_PENDING 2UL
DECLARE_TASK(CanTask, canTask)
DECLARE_TASK(CommissionTask, commissionTask)
DECLARE_TASK(MotorTask, motorTask)

static RK_MAILBOX speedBox, calibrationBox;
static ULONG speedStorage[1], calibrationStorage[1];

static ULONG speedRequests, calibrations, applied;
static ULONG WaitForAbsoluteSpeedCommand(VOID)
{
    if (speedRequests == 0UL)
        kSleep(3U);
    if (speedRequests == 3UL)
        DemoPark();
    ULONG speed = ++speedRequests * 1000UL;
    DesignPattLog("tick=%lu CAN target=%lu", kTickGet(), speed);
    return speed;
}
static ULONG WaitForCalibrationCommand(VOID)
{
    static ULONG requests;
    if (requests != 0UL)
        DemoPark();
    ++requests;
    return 17UL;
}
static RK_BOOL CommissioningModeAllowsCalibration(VOID)
{
    return RK_TRUE;
}
static VOID ExecuteBoundedCalibration(ULONG id)
{
    DesignPattLog("tick=%lu calibration start id=%lu", kTickGet(), id);
    kSleep(8U);
    ++calibrations;
    DesignPattLog("tick=%lu calibration complete id=%lu", kTickGet(), id);
}
static VOID ReportCalibrationRejected(ULONG id)
{
    DesignPattLog("rejected calibration=%lu", id);
    DesignPattCheck(RK_FALSE, "calibration rejected");
}
static VOID UpdateMotorDemand(ULONG target)
{
    ++applied;
    DesignPattLog("tick=%lu motor demand=%lu", kTickGet(), target);
    DesignPattCheck(calibrations == 1UL && target == 3000UL && applied == 1UL,
              "calibration retained and latest speed selected");
    DemoPass();
}

static VOID NotifyMotor_(RK_MAILBOX *mboxPtr)
{
    kEventSet(motorTaskHandle, mboxPtr == &speedBox ? SPEED_CHANGED : CALIB_PENDING);
}

VOID CanTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        ULONG targetRpm = WaitForAbsoluteSpeedCommand();
        kMailboxOverwrite(&speedBox, &targetRpm);
    }
}

VOID CommissionTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        ULONG calibrationId = WaitForCalibrationCommand();
        kMailboxSend(&calibrationBox, &calibrationId, RK_WAIT_FOREVER);
    }
}

VOID MotorTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RK_TASK_EVENT events;
        ULONG command;
        kEventGet(SPEED_CHANGED | CALIB_PENDING, RK_EVENT_ANY, &events, RK_WAIT_FOREVER);
        if ((events & CALIB_PENDING) &&
            kMailboxRecv(&calibrationBox, &command, RK_NO_WAIT) == RK_ERR_SUCCESS)
        {
            if (CommissioningModeAllowsCalibration())
            {
                ExecuteBoundedCalibration(command);
            }
            else
            {
                ReportCalibrationRejected(command);
            }
        }
        if ((events & SPEED_CHANGED) &&
            kMailboxRecv(&speedBox, &command, RK_NO_WAIT) == RK_ERR_SUCCESS)
        {
            UpdateMotorDemand(command);
        }
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(CanTask, canTask, 4U);
    INIT_TASK(CommissionTask, commissionTask, 6U);
    INIT_TASK(MotorTask, motorTask, 5U);
    DesignPattRequire(kMailboxInit(&speedBox, speedStorage, 1U, motorTaskHandle), "kMailboxInit");
    DesignPattRequire(kMailboxInit(&calibrationBox, calibrationStorage, 1U, motorTaskHandle),
                "kMailboxInit");
    DesignPattRequire(kMboxInstallSendCbk(&speedBox, NotifyMotor_), "kMboxInstallSendCbk");
    DesignPattRequire(kMboxInstallSendCbk(&calibrationBox, NotifyMotor_), "kMboxInstallSendCbk");
}
