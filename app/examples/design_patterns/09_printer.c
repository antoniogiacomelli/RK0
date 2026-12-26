/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "09_printer"
#include "demo.h"

typedef struct
{
    ULONG productId, serialNumber;
} LABEL_JOB;

DECLARE_TASK(ScannerTask, scannerTask)
DECLARE_TASK(PrinterTask, printerTask)
static RK_MAILBOX printBox;
static ULONG printStorage[2];

static ULONG nextSerial, accepted, printed;
static VOID WaitForBarcode(ULONG *product, ULONG *serial)
{
    if (nextSerial == 5UL)
        DemoPark();
    *product = 42UL;
    *serial = ++nextSerial;
    DesignPattLog("tick=%lu scan serial=%lu", kTickGet(), *serial);
}
static VOID ShowLabelAccepted(ULONG serial)
{
    DesignPattCheck(serial == ++accepted, "in-order admission");
    DesignPattLog("tick=%lu admitted serial=%lu", kTickGet(), serial);
}
static RK_BOOL PrintLabelAndWaitForOutcome(LABEL_JOB const *job)
{
    DesignPattLog("tick=%lu print start serial=%lu", kTickGet(), job->serialNumber);
    kSleep(8U);
    return job->productId == 42UL;
}
static VOID RecordPrintOutcome(ULONG serial, RK_BOOL success)
{
    DesignPattCheck(success && serial == ++printed, "retained jobs in order");
    DesignPattLog("tick=%lu printed serial=%lu", kTickGet(), serial);
    if (printed == 5UL)
    {
        DesignPattCheck(accepted == 5UL, "all accepted jobs completed");
        DemoPass();
    }
}

VOID ScannerTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        LABEL_JOB job;
        WaitForBarcode(&job.productId, &job.serialNumber);
        kMailboxSend(&printBox, &job, RK_WAIT_FOREVER);
        ShowLabelAccepted(job.serialNumber);
    }
}

VOID PrinterTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        LABEL_JOB job;
        kMailboxRecv(&printBox, &job, RK_WAIT_FOREVER);
        RK_BOOL printed = PrintLabelAndWaitForOutcome(&job);
        RecordPrintOutcome(job.serialNumber, printed);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(ScannerTask, scannerTask, 4U);
    INIT_TASK(PrinterTask, printerTask, 8U);
    DesignPattRequire(kMailboxInit(&printBox, printStorage, 2U, printerTaskHandle), "kMailboxInit");
}
