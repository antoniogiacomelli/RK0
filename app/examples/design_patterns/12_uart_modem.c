/* RK0 interaction-driven design: standalone STM32F103RB example. */
#define DEMO_NAME "12_uart_modem"
#include "demo.h"
#include "demo_timer.h"

#define RX_READY 1UL
#define TX_SPACE 2UL
#define RX_LOST 4UL
#define FIFO_BYTES 128U
#define ISR_BUDGET 16U
DECLARE_TASK(ProtocolTask, protocolTask)

static RK_FIFO rxFifo, txFifo;
static BYTE rxStorage[FIFO_BYTES] K_ALIGN(RK_WORD_SIZE);
static BYTE txStorage[FIFO_BYTES] K_ALIGN(RK_WORD_SIZE);
static volatile RK_BOOL rxLost;

VOID UART_IRQHandler(VOID);
static BYTE incoming[160], outgoing[32];
static volatile UINT readPos, readSize, txCount;
static volatile RK_BOOL txEnabled;
static UINT validFrames, lossCount, parserLength;
static CHAR parser[16];
static RK_BOOL inFrame, frameValid;
static INT ReadUartByte(UINT *errors)
{
    (void)errors;
    return readPos < readSize ? (INT)incoming[readPos++] : -1;
}
static RK_BOOL UartCanTransmit(VOID)
{
    return txEnabled;
}
static VOID WriteUartRegister(BYTE byte)
{
    if (txCount < sizeof outgoing)
        outgoing[txCount++] = byte;
}
static VOID DisableTxReadyInterrupt(VOID)
{
    txEnabled = RK_FALSE;
}
static VOID EnableTxReadyInterrupt(VOID)
{
    txEnabled = RK_TRUE;
}
static VOID FeedFixture(CHAR const *bytes, UINT count)
{
    memcpy(incoming, bytes, count);
    readPos = 0U;
    readSize = count;
    do
    {
        UART_IRQHandler();
    } while (readPos < readSize);
}
static VOID UartFixture(VOID)
{
    static UINT step;
    ++step;
    if (step == 1U)
        FeedFixture("[PING]", 6U);
    else if (step == 4U)
    {
        memset(incoming, 'x', sizeof incoming);
        readPos = 0U;
        readSize = sizeof incoming;
        do
        {
            UART_IRQHandler();
        } while (readPos < readSize);
    }
    else if (step == 7U)
        FeedFixture("[NEXT]", 6U);
    else
        UART_IRQHandler();
}
static VOID EnableUartRxInterrupt(VOID)
{
    DemoStartTimer(30000UL, UartFixture);
}
static VOID ResetParserAfterReceiveLoss(VOID)
{
    inFrame = RK_FALSE;
    parserLength = 0U;
    frameValid = RK_FALSE;
    ++lossCount;
    DesignPattLog("RX loss: FIFO flushed and parser reset");
}
static RK_BOOL ParserFeedByte(BYTE byte)
{
    if (byte == '[')
    {
        inFrame = RK_TRUE;
        parserLength = 0U;
        frameValid = RK_FALSE;
    }
    else if (byte == ']' && inFrame)
    {
        inFrame = RK_FALSE;
        parser[parserLength] = 0;
        frameValid = strcmp(parser, "PING") == 0 || strcmp(parser, "NEXT") == 0;
        return RK_TRUE;
    }
    else if (inFrame && parserLength + 1U < sizeof parser)
        parser[parserLength++] = (CHAR)byte;
    return RK_FALSE;
}
static RK_BOOL ParserFrameValid(VOID)
{
    return frameValid;
}
static ULONG BuildModemResponse(BYTE *response, ULONG capacity)
{
    DesignPattCheck(capacity >= 3UL, "response capacity");
    DesignPattLog("valid modem frame=%s", parser);
    ++validFrames;
    memcpy(response, "OK\n", 3U);
    return 3UL;
}
static VOID VerifyResponses(VOID)
{
    kSleep(4U); /* permit the timer-driven TX-ready fixture to drain */
    DesignPattLog("TX bytes=%u (expected %lu)", txCount, validFrames * 3UL);
    DesignPattCheck(txCount == validFrames * 3UL, "TX FIFO drained");
    if (validFrames == 2U)
    {
        DesignPattCheck(lossCount == 1U && memcmp(outgoing, "OK\nOK\n", 6U) == 0,
                  "overflow recovery and ordered TX");
        DemoPass();
    }
}

VOID UART_IRQHandler(VOID)
{
    RK_CR_AREA
    UINT received = 0U, sent = 0U, errors = 0U;
    RK_BOOL lost = RK_FALSE;
    BYTE byte;
    RK_CR_ENTER
    for (UINT i = 0U; i < ISR_BUDGET; ++i)
    {
        INT data = ReadUartByte(&errors); /* negative: no unread byte */
        if (data < 0)
        {
            break;
        }
        byte = (BYTE)data;
        if (kFIFOWrite(&rxFifo, &byte, 1U) != 1U)
        {
            lost = RK_TRUE;
        }
        ++received;
    }
    while (sent < ISR_BUDGET && UartCanTransmit() && kFIFORead(&txFifo, &byte, 1U) == 1U)
    {
        WriteUartRegister(byte);
        ++sent;
    }
    if (kFIFOIsEmpty(&txFifo))
    {
        DisableTxReadyInterrupt();
    }
    if (lost || errors)
    {
        rxLost = RK_TRUE;
    }
    RK_CR_EXIT
    if (received)
    {
        kEventSet(protocolTaskHandle, RX_READY);
    }
    if (lost || errors)
    {
        kEventSet(protocolTaskHandle, RX_LOST);
    }
    if (sent)
    {
        kEventSet(protocolTaskHandle, TX_SPACE);
    }
}

static ULONG ReadByte_(BYTE *bytePtr, RK_BOOL *lostPtr)
{
    RK_CR_AREA
    RK_CR_ENTER
    *lostPtr = rxLost;
    if (rxLost)
    {
        /* No position marker exists for the gap; flush the bounded FIFO. */
        while (kFIFORead(&rxFifo, bytePtr, 1U))
        {
        }
        rxLost = RK_FALSE;
    }
    ULONG count = kFIFORead(&rxFifo, bytePtr, 1U);
    RK_CR_EXIT
    return count;
}

static VOID SendByte_(BYTE byte)
{
    while (1)
    {
        DemoParkIfFinished();
        RK_CR_AREA
        RK_CR_ENTER
        ULONG count = kFIFOWrite(&txFifo, &byte, 1U);
        if (count)
        {
            EnableTxReadyInterrupt();
        }
        RK_CR_EXIT
        if (count)
        {
            return;
        }
        kEventGet(TX_SPACE, RK_EVENT_ALL, NULL, RK_WAIT_FOREVER);
    }
}

VOID ProtocolTask(VOID *argsPtr)
{
    (void)argsPtr;
    EnableUartRxInterrupt();
    while (1)
    {
        DemoParkIfFinished();
        RK_TASK_EVENT events;
        kEventGet(RX_READY | RX_LOST, RK_EVENT_ANY, &events, RK_WAIT_FOREVER);
        while (1)
        {
            DemoParkIfFinished();
            BYTE byte;
            RK_BOOL lost;
            ULONG count = ReadByte_(&byte, &lost);
            if (lost)
            {
                /* Discard partial framing, then require a new valid boundary. */
                ResetParserAfterReceiveLoss();
            }
            if (!count)
            {
                break;
            }
            if (ParserFeedByte(byte) && ParserFrameValid())
            {
                BYTE response[64];
                ULONG size = BuildModemResponse(response, sizeof response);
                for (ULONG i = 0UL; i < size; ++i)
                {
                    SendByte_(response[i]);
                }
                VerifyResponses();
            }
        }
    }
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(ProtocolTask, protocolTask, 5U);
    DesignPattRequire(kFIFOInit(&rxFifo, rxStorage, sizeof rxStorage), "kFIFOInit");
    DesignPattRequire(kFIFOInit(&txFifo, txStorage, sizeof txStorage), "kFIFOInit");
}
