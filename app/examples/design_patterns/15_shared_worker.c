/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "15_shared_worker"
#include "demo.h"

#define LOG_MAINTENANCE 1UL
#define EXPORT_SNAPSHOT 2UL
typedef struct
{
    ULONG kind, requestId;
} WORK_REQUEST;

DECLARE_TASK(MaintenanceTask, maintenanceTask)
DECLARE_TASK(DiagnosticClientTask, diagnosticClientTask)
DECLARE_TASK(WorkerTask, workerTask)
static RK_MAILBOX workBox;
static ULONG workStorage[2];

static RK_TICK requestStamp, maintenanceEnd;
static ULONG WaitForDiagnosticRequest(VOID)
{
    static RK_BOOL sent;
    if (sent)
        DemoPark();
    sent = RK_TRUE;
    kSleep(1002U);
    requestStamp = kTickGet();
    DesignPattLog("tick=%lu urgent export requested", requestStamp);
    return 1UL;
}
static VOID ReportExportAccepted(ULONG id)
{
    DesignPattLog("tick=%lu export admitted id=%lu", kTickGet(), id);
}
static VOID MaintainLogStorage(VOID)
{
    DesignPattLog("tick=%lu worker maintenance start", kTickGet());
    kSleep(12U);
    maintenanceEnd = kTickGet();
    DesignPattLog("tick=%lu worker maintenance end", maintenanceEnd);
}
static VOID ExportDiagnosticSnapshot(ULONG id)
{
    DesignPattLog("tick=%lu export id=%lu wait=%lu ticks", kTickGet(), id, kTickGet() - requestStamp);
    DesignPattCheck(maintenanceEnd != 0U && kTickGet() >= maintenanceEnd &&
                  kTickGet() - requestStamp >= 9U,
              "serial worker delays urgent request");
    DemoPass();
}

VOID MaintenanceTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG requestId = 0UL;
    while (1)
    {
        DemoParkIfFinished();
        kSleepRelease(1000U);
        WORK_REQUEST request = {LOG_MAINTENANCE, ++requestId};
        kMailboxSend(&workBox, &request, RK_WAIT_FOREVER);
    }
}

VOID DiagnosticClientTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        WORK_REQUEST request = {EXPORT_SNAPSHOT, WaitForDiagnosticRequest()};
        kMailboxSend(&workBox, &request, RK_WAIT_FOREVER);
        ReportExportAccepted(request.requestId);
    }
}

VOID WorkerTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        WORK_REQUEST request;
        kMailboxRecv(&workBox, &request, RK_WAIT_FOREVER);
        if (request.kind == LOG_MAINTENANCE)
        {
            MaintainLogStorage();
        }
        else if (request.kind == EXPORT_SNAPSHOT)
        {
            ExportDiagnosticSnapshot(request.requestId);
        }
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(DiagnosticClientTask, diagnosticClientTask, 3U);
    INIT_TASK(MaintenanceTask, maintenanceTask, 7U);
    INIT_TASK(WorkerTask, workerTask, 9U);
    DesignPattRequire(kMailboxInit(&workBox, workStorage, 2U, workerTaskHandle), "kMailboxInit");
}
