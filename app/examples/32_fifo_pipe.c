/* SPDX-License-Identifier: Apache-2.0 */
/* Byte FIFO boundaries and a blocking pipe composed from a monitor. */
#include <kapi.h>
#include <stdio.h>
#include <string.h>

#define STACKSIZE 192U

static VOID Check_(RK_BOOL const ok, CHAR const *const wherePtr)
{
    if (ok == RK_FALSE)
    {
        printf("FP FAIL %s\r\n", wherePtr);
        while (1) { }
    }
}

static VOID PipeRequire_(RK_ERR const err)
{
    Check_((RK_BOOL)(err == RK_ERR_SUCCESS), "pipe monitor operation");
}

typedef struct
{
    RK_FIFO fifo;
    RK_MUTEX lock;
    RK_CONDVAR readable;
    RK_CONDVAR writable;
    UINT readers;
    UINT writers;
} PIPE;

static VOID PipeInit_(PIPE *const pipePtr, VOID *const bufPtr, ULONG const capacity,
                     UINT const readers, UINT const writers)
{
    PipeRequire_(kFIFOInit(&pipePtr->fifo, bufPtr, capacity));
    PipeRequire_(kCondVarInit(&pipePtr->readable, &pipePtr->lock));
    PipeRequire_(kSleepQueueInit(&pipePtr->writable, RK_WAIT_PRIORITY));
    pipePtr->readers = readers;
    pipePtr->writers = writers;
}

static VOID PipeWake_(RK_CONDVAR *const conditionPtr)
{
    RK_ERR const err = kCondVarBroadcast(conditionPtr);
    if (err != RK_ERR_EMPTY_WAITING_QUEUE)
    {
        PipeRequire_(err);
    }
}

static RK_BOOL PipeIsBroken_(PIPE *const pipePtr)
{
    PipeRequire_(kMutexLock(&pipePtr->lock, RK_WAIT_FOREVER));
    RK_BOOL const broken = (RK_BOOL)((pipePtr->readers == 0U) && (pipePtr->writers != 0U));
    PipeRequire_(kMutexUnlock(&pipePtr->lock));
    return (broken);
}

static VOID PipeAttachReader_(PIPE *const pipePtr)
{
    PipeRequire_(kMutexLock(&pipePtr->lock, RK_WAIT_FOREVER));
    pipePtr->readers++;
    PipeRequire_(kMutexUnlock(&pipePtr->lock));
}

static VOID PipeAttachWriter_(PIPE *const pipePtr)
{
    PipeRequire_(kMutexLock(&pipePtr->lock, RK_WAIT_FOREVER));
    pipePtr->writers++;
    PipeRequire_(kMutexUnlock(&pipePtr->lock));
}

static VOID PipeDetachReader_(PIPE *const pipePtr)
{
    PipeRequire_(kMutexLock(&pipePtr->lock, RK_WAIT_FOREVER));
    pipePtr->readers--;
    if (pipePtr->readers == 0U)
    {
        PipeWake_(&pipePtr->writable);
    }
    PipeRequire_(kMutexUnlock(&pipePtr->lock));
}

static VOID PipeDetachWriter_(PIPE *const pipePtr)
{
    PipeRequire_(kMutexLock(&pipePtr->lock, RK_WAIT_FOREVER));
    pipePtr->writers--;
    if (pipePtr->writers == 0U)
    {
        PipeWake_(&pipePtr->readable);
    }
    PipeRequire_(kMutexUnlock(&pipePtr->lock));
}

static ULONG PipeWrite_(PIPE *const pipePtr, VOID const *const srcBufPtr, ULONG const bytes)
{
    if ((bytes == 0UL) || (srcBufPtr == NULL))
    {
        return (0UL);
    }

    PipeRequire_(kMutexLock(&pipePtr->lock, RK_WAIT_FOREVER));
    while ((pipePtr->readers != 0U) && kFIFOIsFull(&pipePtr->fifo))
    {
        PipeRequire_(kCondVarWait(&pipePtr->writable, &pipePtr->lock, RK_WAIT_FOREVER));
    }
    ULONG count = 0UL;
    if (pipePtr->readers != 0U)
    {
        count = kFIFOWrite(&pipePtr->fifo, srcBufPtr, bytes);
        PipeWake_(&pipePtr->readable);
    }
    PipeRequire_(kMutexUnlock(&pipePtr->lock));
    return (count);
}

static ULONG PipeRead_(PIPE *const pipePtr, VOID *const dstBufPtr, ULONG const bytes)
{
    if ((bytes == 0UL) || (dstBufPtr == NULL))
    {
        return (0UL);
    }

    PipeRequire_(kMutexLock(&pipePtr->lock, RK_WAIT_FOREVER));
    while ((pipePtr->writers != 0U) && kFIFOIsEmpty(&pipePtr->fifo))
    {
        PipeRequire_(kCondVarWait(&pipePtr->readable, &pipePtr->lock, RK_WAIT_FOREVER));
    }
    ULONG const count = kFIFORead(&pipePtr->fifo, dstBufPtr, bytes);
    if (count != 0UL)
    {
        PipeWake_(&pipePtr->writable);
    }
    PipeRequire_(kMutexUnlock(&pipePtr->lock));
    return (count);
}

static VOID CheckFIFO_(VOID)
{
    RK_FIFO fifo;
    BYTE fifoBuf[RK_WORD_SIZE + 8U] K_ALIGN(RK_WORD_SIZE);
    BYTE inputBuf[] K_ALIGN(RK_WORD_SIZE) = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U};
    BYTE outputBuf[13] K_ALIGN(RK_WORD_SIZE);
    memset(fifoBuf, 0xFF, sizeof(fifoBuf));
    memset(outputBuf, 0xFF, sizeof(outputBuf));

#if (RK_CONF_ERR_CHECK == ON)
    Check_((RK_BOOL)(kFIFOInit(NULL, fifoBuf, 7UL) == RK_ERR_INVALID_PARAM),
           "NULL FIFO");
    Check_((RK_BOOL)(kFIFOInit(&fifo, NULL, 7UL) == RK_ERR_INVALID_PARAM),
           "NULL storage");
    Check_((RK_BOOL)(kFIFOInit(&fifo, fifoBuf, 0UL) == RK_ERR_INVALID_PARAM),
           "zero capacity");
    Check_((RK_BOOL)(kFIFOInit(&fifo, fifoBuf + 1U, 7UL) == RK_ERR_INVALID_PARAM),
           "unaligned storage");
#endif
    PipeRequire_(kFIFOInit(&fifo, fifoBuf + RK_WORD_SIZE, 7UL));
    Check_((RK_BOOL)(kFIFOIsEmpty(&fifo) && !kFIFOIsFull(&fifo)), "initial state");
    Check_((RK_BOOL)(kFIFORead(&fifo, outputBuf, sizeof(outputBuf)) == 0UL), "empty read");
#if (RK_CONF_ERR_CHECK == ON)
    Check_((RK_BOOL)(kFIFOWrite(&fifo, NULL, 3UL) == 0UL), "NULL source");
    Check_((RK_BOOL)(kFIFORead(&fifo, NULL, 3UL) == 0UL), "NULL destination");
#endif
    Check_((RK_BOOL)(kFIFOWrite(&fifo, inputBuf, 0UL) == 0UL), "zero write");
    Check_((RK_BOOL)(kFIFORead(&fifo, outputBuf, 0UL) == 0UL), "zero read");

    Check_((RK_BOOL)(kFIFOWrite(&fifo, inputBuf + 1U, 5UL) == 5UL), "first write");
    Check_((RK_BOOL)(kFIFORead(&fifo, outputBuf + 1U, 3UL) == 3UL), "first read");
    Check_((RK_BOOL)(kFIFOWrite(&fifo, inputBuf + 6U, 5UL) == 5UL), "wrapped write");
    Check_(kFIFOIsFull(&fifo), "full capacity usable");
    Check_((RK_BOOL)(kFIFOWrite(&fifo, inputBuf, 1UL) == 0UL), "full write");
    Check_((RK_BOOL)(kFIFORead(&fifo, outputBuf + 4U, 8UL) == 7UL), "wrapped short read");
    Check_(kFIFOIsEmpty(&fifo), "empty after drain");
    Check_((RK_BOOL)(memcmp(outputBuf + 1U, inputBuf + 1U, 10U) == 0), "byte order");
    Check_((RK_BOOL)((fifoBuf[RK_WORD_SIZE - 1U] == 0xFFU) &&
                     (fifoBuf[RK_WORD_SIZE + 7U] == 0xFFU) &&
                     (outputBuf[0] == 0xFFU) && (outputBuf[11] == 0xFFU)), "copy bounds");

    PipeRequire_(kFIFOInit(&fifo, fifoBuf, 1UL));
    Check_((RK_BOOL)(kFIFOWrite(&fifo, inputBuf + 1U, 10UL) == 1UL), "short write");
    Check_(kFIFOIsFull(&fifo), "single byte full");
    Check_((RK_BOOL)((kFIFORead(&fifo, outputBuf, 2UL) == 1UL) &&
                     (outputBuf[0] == inputBuf[1])), "single byte read");
    Check_(kFIFOIsEmpty(&fifo), "single byte empty");
}

RK_DECLARE_TASK(readerHandle, ReaderTask, readerStack, STACKSIZE)
RK_DECLARE_TASK(writerHandle, WriterTask, writerStack, STACKSIZE)

static PIPE pipe;
static BYTE pipeBuf[5] K_ALIGN(RK_WORD_SIZE);
static PIPE brokenPipe;
static BYTE brokenBuf[1] K_ALIGN(RK_WORD_SIZE);
static PIPE unreadPipe;
static BYTE unreadBuf[1] K_ALIGN(RK_WORD_SIZE);
static BYTE const streamBuf[] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U};
static volatile RK_BOOL brokenWriterDone;
static volatile RK_BOOL reconnectGo;

int main(void)
{
    kCoreInit();
    kInit();
    while (1) { }
}

VOID kApplicationInit(VOID)
{
    CheckFIFO_();
    PipeInit_(&pipe, pipeBuf, sizeof(pipeBuf), 1U, 1U);
    PipeInit_(&brokenPipe, brokenBuf, sizeof(brokenBuf), 2U, 1U);
    PipeInit_(&unreadPipe, unreadBuf, sizeof(unreadBuf), 0U, 1U);
    PipeRequire_(kTaskInit(&readerHandle, ReaderTask, RK_NO_ARGS, "reader",
                           readerStack, STACKSIZE, 2U, RK_PREEMPT));
    PipeRequire_(kTaskInit(&writerHandle, WriterTask, RK_NO_ARGS, "writer",
                           writerStack, STACKSIZE, 5U, RK_PREEMPT));
}

VOID WriterTask(VOID *argsPtr)
{
    (void)argsPtr;
    Check_(PipeIsBroken_(&unreadPipe), "writer without a reader");
    Check_((RK_BOOL)(PipeWrite_(&unreadPipe, streamBuf, 1UL) == 0UL),
           "broken pipe rejects write even with space");
    Check_(kFIFOIsEmpty(&unreadPipe.fifo), "broken pipe remains empty");
    PipeDetachWriter_(&unreadPipe);
    Check_((RK_BOOL)(!PipeIsBroken_(&unreadPipe)), "no connected endpoints");

    Check_((RK_BOOL)(readerHandle->waitingQueuePtr == &pipe.readable.waitingQueue),
           "reader suspended on empty pipe");
    ULONG sent = 0UL;
    while (sent < sizeof(streamBuf))
    {
        ULONG const count = PipeWrite_(&pipe, streamBuf + sent, sizeof(streamBuf) - sent);
        Check_((RK_BOOL)((count != 0UL) && (count <= sizeof(pipeBuf))), "pipe write count");
        sent += count;
    }
    PipeDetachWriter_(&pipe);

    Check_((RK_BOOL)(PipeWrite_(&brokenPipe, streamBuf, 1UL) == 1UL),
           "fill pipe with connected readers");
    Check_((RK_BOOL)(PipeWrite_(&brokenPipe, streamBuf + 1U, 1UL) == 0UL),
           "blocked write ends when last reader detaches");
    Check_(PipeIsBroken_(&brokenPipe), "broken while writer remains connected");
    PipeDetachWriter_(&brokenPipe);
    brokenWriterDone = RK_TRUE;

    while (!reconnectGo)
    {
        kSleep(1UL);
    }
    PipeAttachWriter_(&brokenPipe);
    Check_((RK_BOOL)(PipeWrite_(&brokenPipe, streamBuf + 1U, 1UL) == 1UL),
           "writer resumes after reattachment");
    PipeDetachWriter_(&brokenPipe);
    while (1)
    {
        kSleep(RK_MS_TO_TICKS(1000UL));
    }
}

VOID ReaderTask(VOID *argsPtr)
{
    (void)argsPtr;
    BYTE recvBuf[sizeof(streamBuf)];
    ULONG count = PipeRead_(&pipe, recvBuf, 3UL);
    Check_((RK_BOOL)(count == 3UL), "initial pipe read");

    RK_TICK const deadline = K_TICK_ADD(kTickGet(), RK_MS_TO_TICKS(1000UL));
    while (writerHandle->waitingQueuePtr != &pipe.writable.waitingQueue)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(deadline)), "writer suspended on full pipe");
        kSleep(1UL);
    }

    ULONG total = count;
    while (total < sizeof(recvBuf))
    {
        count = PipeRead_(&pipe, recvBuf + total, sizeof(recvBuf) - total);
        Check_((RK_BOOL)((count != 0UL) && (count <= sizeof(pipeBuf))), "pipe read count");
        total += count;
    }
    Check_((RK_BOOL)(memcmp(recvBuf, streamBuf, sizeof(streamBuf)) == 0), "pipe byte order");
    Check_(kFIFOIsEmpty(&pipe.fifo), "pipe drained");
    Check_((RK_BOOL)(PipeRead_(&pipe, recvBuf, 1UL) == 0UL), "end of stream");
    PipeDetachReader_(&pipe);
    Check_((RK_BOOL)(!PipeIsBroken_(&pipe)), "normal pipe completion");

    PipeDetachReader_(&brokenPipe);
    Check_((RK_BOOL)(!PipeIsBroken_(&brokenPipe)), "one reader remains connected");
    RK_TICK const brokenDeadline = K_TICK_ADD(kTickGet(), RK_MS_TO_TICKS(1000UL));
    while (writerHandle->waitingQueuePtr != &brokenPipe.writable.waitingQueue)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(brokenDeadline)), "writer waits for room");
        kSleep(1UL);
    }
    PipeDetachReader_(&brokenPipe);
    Check_(PipeIsBroken_(&brokenPipe), "last reader detached");
    while (!brokenWriterDone)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(brokenDeadline)), "broken writer wakes");
        kSleep(1UL);
    }
    Check_((RK_BOOL)(!PipeIsBroken_(&brokenPipe)), "writer also detached");

    PipeAttachReader_(&brokenPipe);
    reconnectGo = RK_TRUE;
    RK_TICK const reconnectDeadline = K_TICK_ADD(kTickGet(), RK_MS_TO_TICKS(1000UL));
    while (writerHandle->waitingQueuePtr != &brokenPipe.writable.waitingQueue)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(reconnectDeadline)), "reattached writer waits for room");
        kSleep(1UL);
    }
    Check_((RK_BOOL)(!PipeIsBroken_(&brokenPipe)), "both endpoints reattached");
    Check_((RK_BOOL)((PipeRead_(&brokenPipe, recvBuf, 1UL) == 1UL) &&
                     (recvBuf[0] == streamBuf[0])), "buffered data survives detachment");
    Check_((RK_BOOL)((PipeRead_(&brokenPipe, recvBuf, 1UL) == 1UL) &&
                     (recvBuf[0] == streamBuf[1])), "reader resumes after reattachment");
    Check_((RK_BOOL)(PipeRead_(&brokenPipe, recvBuf, 1UL) == 0UL),
           "end of stream after reattached writer detaches");
    PipeDetachReader_(&brokenPipe);
    printf("FP PASS byte FIFO and blocking pipe\r\n");
    while (1)
    {
        kSleep(RK_MS_TO_TICKS(1000UL));
    }
}
