/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "13_terminal"
#include "demo.h"
#include "demo_timer.h"

#define RX_READY 1UL
#define LINE_WORDS 8U
#define LINE_BYTES (LINE_WORDS * sizeof(ULONG))
DECLARE_TASK(LineTask, lineTask)
DECLARE_TASK(ShellTask, shellTask)

static RK_FIFO rxFifo;
static BYTE rxStorage[128] K_ALIGN(RK_WORD_SIZE);
static RK_MAILBOX lineBox;
static ULONG lineStorage[LINE_WORDS];
static ULONG editStorage[LINE_WORDS];
static ULONG length;
static RK_BOOL wasCr, discardLine;
static volatile RK_BOOL rxLost;

VOID UART_IRQHandler(VOID);
static BYTE incoming[160];
static UINT readPos, readSize;
static ULONG executed, receiveLosses, overlongLines;
static INT ReadUartByte(UINT *errors)
{
    (void)errors;
    return readPos < readSize ? (INT)incoming[readPos++] : -1;
}
static VOID FeedFixture(CHAR const *bytes, UINT count)
{
    if (bytes != NULL)
        memcpy(incoming, bytes, count);
    readPos = 0U;
    readSize = count;
    do
    {
        UART_IRQHandler();
    } while (readPos < readSize);
}
static VOID TerminalFixture(VOID)
{
    static UINT step;
    ++step;
    if (step == 1U)
        FeedFixture("statux\bs\r\n", sizeof("statux\bs\r\n") - 1U);
    else if (step == 3U)
    {
        memset(incoming, 'z', 40U);
        incoming[40] = '\r';
        FeedFixture(NULL, 41U);
    }
    else if (step == 5U)
    {
        memset(incoming, 'x', sizeof incoming);
        FeedFixture(NULL, sizeof incoming);
    }
    else if (step == 7U)
        FeedFixture("bad\rCAL\r\n", sizeof("bad\rCAL\r\n") - 1U);
}
static VOID EnableUartRxInterrupt(VOID)
{
    DemoStartTimer(40000UL, TerminalFixture);
}
static VOID ExecuteInstrumentCommand(CHAR const *command)
{
    DesignPattLog("shell committed line=%s", command);
    ++executed;
    DesignPattCheck((executed == 1UL && strcmp(command, "status") == 0) ||
                  (executed == 2UL && strcmp(command, "CAL") == 0),
              "only complete valid commands");
    if (executed == 2UL)
    {
        DesignPattLog("overlong lines discarded=%lu RX loss recoveries=%lu", overlongLines,
                receiveLosses);
        DesignPattCheck(overlongLines == 1UL && receiveLosses == 1UL, "both rejection paths exercised");
        DemoPass();
    }
}

VOID UART_IRQHandler(VOID)
{
    RK_CR_AREA
    UINT errors = 0U;
    RK_CR_ENTER
    for (UINT i = 0U; i < 16U; ++i)
    {
        INT data = ReadUartByte(&errors);
        if (data < 0)
        {
            break;
        }
        BYTE byte = (BYTE)data;
        if (kFIFOWrite(&rxFifo, &byte, 1U) != 1U)
        {
            rxLost = RK_TRUE;
        }
    }
    if (errors)
    {
        rxLost = RK_TRUE;
    }
    RK_CR_EXIT
    kEventSet(lineTaskHandle, RX_READY);
}

static VOID EditByte_(CHAR ch, RK_BOOL *submittedPtr)
{
    CHAR *linePtr = (CHAR *)editStorage;
    *submittedPtr = RK_FALSE;
    if (ch == '\n' && wasCr)
    {
        wasCr = RK_FALSE;
        return;
    }
    wasCr = (ch == '\r');
    if (ch == '\r' || ch == '\n')
    {
        if (!discardLine && length != 0U)
        {
            linePtr[length] = 0;
            *submittedPtr = RK_TRUE;
        }
        length = 0U;
        discardLine = RK_FALSE;
    }
    else if (!discardLine)
    {
        if (ch == '\b' || ch == 127)
        {
            if (length)
            {
                --length;
            }
        }
        else if (length + 1U < LINE_BYTES)
        {
            linePtr[length++] = ch;
        }
        else
        {
            discardLine = RK_TRUE;
            ++overlongLines;
        }
    }
}

VOID LineTask(VOID *argsPtr)
{
    (void)argsPtr;
    EnableUartRxInterrupt();
    while (1)
    {
        DemoParkIfFinished();
        kEventGet(RX_READY, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
        while (1)
        {
            DemoParkIfFinished();
            RK_CR_AREA
            BYTE byte;
            ULONG count;
            RK_BOOL submitted = RK_FALSE;
            RK_CR_ENTER
            if (rxLost)
            {
                /* Discard bytes on both sides of the unknown gap. */
                while (kFIFORead(&rxFifo, &byte, 1U))
                {
                }
                length = 0U;
                wasCr = RK_FALSE;
                discardLine = RK_TRUE;
                rxLost = RK_FALSE;
                ++receiveLosses;
            }
            count = kFIFORead(&rxFifo, &byte, 1U);
            if (count)
            {
                EditByte_((CHAR)byte, &submitted);
            }
            RK_CR_EXIT
            if (!count)
            {
                break;
            }
            if (submitted)
            {
                /* Completed before any later receive loss; copy before reuse. */
                kMailboxSend(&lineBox, editStorage, RK_WAIT_FOREVER);
                memset(editStorage, 0, sizeof editStorage);
            }
        }
    }
}

VOID ShellTask(VOID *argsPtr)
{
    (void)argsPtr;
    ULONG command[LINE_WORDS];
    while (1)
    {
        DemoParkIfFinished();
        kMailboxRecv(&lineBox, command, RK_WAIT_FOREVER);
        ExecuteInstrumentCommand((CHAR const *)command);
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(LineTask, lineTask, 4U);
    INIT_TASK(ShellTask, shellTask, 7U);
    DesignPattRequire(kFIFOInit(&rxFifo, rxStorage, sizeof rxStorage), "kFIFOInit");
    DesignPattRequire(kMailboxInit(&lineBox, lineStorage, LINE_WORDS, shellTaskHandle), "kMailboxInit");
}
