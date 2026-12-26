/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "14_flash_completion"
#include "demo.h"
#include "demo_timer.h"

#define PROGRAM_PENDING 1UL
#define PROGRAM_DONE 2UL
#define RESULT_READY 4UL
#define PAGE_DATA_WORDS 6U

typedef struct
{
    ULONG sequence, address;
    ULONG data[PAGE_DATA_WORDS];
} PROGRAM_REQUEST;

typedef struct
{
    ULONG sequence, status;
} PROGRAM_RESULT;

DECLARE_TASK(LoaderTask, loaderTask)
DECLARE_TASK(FlashTask, flashTask)
static RK_MAILBOX requestBox;
static ULONG requestStorage[8];
static PROGRAM_REQUEST activeRequest;
static PROGRAM_RESULT result;
static volatile ULONG deviceStatus;
static RK_BOOL busy;

VOID FlashCompletion_IRQHandler(VOID);
static ULONG completed, requested;
static volatile RK_TICK completionTick;
static volatile RK_BOOL completionPending;
static VOID FlashFixture(VOID)
{
    if (completionPending && kTickGet() >= completionTick)
    {
        completionPending = RK_FALSE;
        FlashCompletion_IRQHandler();
    }
}
static ULONG ReadAndAcknowledgeFlashCompletion(VOID)
{
    return activeRequest.sequence == 2UL ? 1UL : 0UL;
}
static VOID WaitForValidatedProgramRequest(PROGRAM_REQUEST *request)
{
    if (requested == 3UL)
        DemoPark();
    request->sequence = ++requested;
    request->address = 0x1000UL + 32UL * requested;
    for (UINT i = 0U; i < PAGE_DATA_WORDS; ++i)
        request->data[i] = requested * 100UL + i;
    DesignPattLog("tick=%lu loader submitted seq=%lu", kTickGet(), requested);
}
static VOID StartExternalFlashProgram(PROGRAM_REQUEST const *request)
{
    static RK_BOOL timerStarted;
    DesignPattCheck(request->data[5] == request->sequence * 100UL + 5UL,
              "copied persistent active request");
    DesignPattLog("tick=%lu flash start seq=%lu addr=0x%lx", kTickGet(), request->sequence,
            request->address);
    completionTick = kTickGet() + 5U;
    completionPending = RK_TRUE;
    if (!timerStarted)
    {
        timerStarted = RK_TRUE;
        DemoStartTimer(10000UL, FlashFixture);
    }
}
static VOID ReportProgrammingResult(ULONG seq, ULONG status)
{
    DesignPattLog("tick=%lu completion delivered seq=%lu status=%lu", kTickGet(), seq, status);
    DesignPattCheck(seq == ++completed && status == (seq == 2UL ? 1UL : 0UL) &&
                  kTickGet() >= completionTick,
              "completion identity and status");
    if (completed == 3UL)
        DemoPass();
}

static VOID RequestPending_(RK_MAILBOX *mboxPtr)
{
    (void)mboxPtr;
    kEventSet(flashTaskHandle, PROGRAM_PENDING);
}

/* Board completion hook: asserted when the program operation has ended,
   not merely when its SPI command has been transmitted. */
VOID FlashCompletion_IRQHandler(VOID)
{
    deviceStatus = ReadAndAcknowledgeFlashCompletion();
    kEventSet(flashTaskHandle, PROGRAM_DONE);
}

VOID LoaderTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        PROGRAM_REQUEST request;
        WaitForValidatedProgramRequest(&request);
        kMailboxSend(&requestBox, &request, RK_WAIT_FOREVER);
        kEventGet(RESULT_READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
        ReportProgrammingResult(result.sequence, result.status);
    }
}

VOID FlashTask(VOID *argsPtr)
{
    (void)argsPtr;
    while (1)
    {
        DemoParkIfFinished();
        RK_TASK_EVENT events;
        kEventGet(PROGRAM_PENDING | PROGRAM_DONE, RK_EVENT_ANY, &events, RK_WAIT_FOREVER);
        if ((events & PROGRAM_DONE) && busy)
        {
            result.sequence = activeRequest.sequence;
            result.status = deviceStatus;
            busy = RK_FALSE;
            kEventSet(loaderTaskHandle, RESULT_READY);
        }
        if (!busy && kMailboxRecv(&requestBox, &activeRequest, RK_NO_WAIT) == RK_ERR_SUCCESS)
        {
            busy = RK_TRUE;
            /* Starts background programming; returns before completion. */
            StartExternalFlashProgram(&activeRequest);
        }
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(LoaderTask, loaderTask, 4U);
    INIT_TASK(FlashTask, flashTask, 5U);
    DesignPattRequire(kMailboxInit(&requestBox, requestStorage, 8U, flashTaskHandle), "kMailboxInit");
    DesignPattRequire(kMboxInstallSendCbk(&requestBox, RequestPending_), "kMboxInstallSendCbk");
    busy = RK_FALSE;
}
