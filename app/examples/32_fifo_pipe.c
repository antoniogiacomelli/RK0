/* SPDX-License-Identifier: Apache-2.0 */
/* Byte FIFO boundaries and a blocking pipe composed from a monitor. */
#include <kapi.h>
#include <stdio.h>
#include <string.h>

#define STACKSIZE 192U

static VOID Check_(RK_BOOL const ok, CHAR const *const where)
{
    if (ok == RK_FALSE)
    {
        printf("FP FAIL %s\r\n", where);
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

static VOID PipeInit_(PIPE *const pipe, VOID *const storage, ULONG const capacity,
                     UINT const readers, UINT const writers)
{
    PipeRequire_(kFIFOInit(&pipe->fifo, storage, capacity));
    PipeRequire_(kCondVarInit(&pipe->readable, &pipe->lock));
    PipeRequire_(kSleepQueueInit(&pipe->writable, RK_WAIT_PRIORITY));
    pipe->readers = readers;
    pipe->writers = writers;
}

static VOID PipeWake_(RK_CONDVAR *const condition)
{
    RK_ERR const err = kCondVarBroadcast(condition);
    if (err != RK_ERR_EMPTY_WAITING_QUEUE)
    {
        PipeRequire_(err);
    }
}

static RK_BOOL PipeIsBroken_(PIPE *const pipe)
{
    PipeRequire_(kMutexLock(&pipe->lock, RK_WAIT_FOREVER));
    RK_BOOL const broken = (RK_BOOL)((pipe->readers == 0U) && (pipe->writers != 0U));
    PipeRequire_(kMutexUnlock(&pipe->lock));
    return (broken);
}

static VOID PipeAttachReader_(PIPE *const pipe)
{
    PipeRequire_(kMutexLock(&pipe->lock, RK_WAIT_FOREVER));
    pipe->readers++;
    PipeRequire_(kMutexUnlock(&pipe->lock));
}

static VOID PipeAttachWriter_(PIPE *const pipe)
{
    PipeRequire_(kMutexLock(&pipe->lock, RK_WAIT_FOREVER));
    pipe->writers++;
    PipeRequire_(kMutexUnlock(&pipe->lock));
}

static VOID PipeDetachReader_(PIPE *const pipe)
{
    PipeRequire_(kMutexLock(&pipe->lock, RK_WAIT_FOREVER));
    pipe->readers--;
    if (pipe->readers == 0U)
    {
        PipeWake_(&pipe->writable);
    }
    PipeRequire_(kMutexUnlock(&pipe->lock));
}

static VOID PipeDetachWriter_(PIPE *const pipe)
{
    PipeRequire_(kMutexLock(&pipe->lock, RK_WAIT_FOREVER));
    pipe->writers--;
    if (pipe->writers == 0U)
    {
        PipeWake_(&pipe->readable);
    }
    PipeRequire_(kMutexUnlock(&pipe->lock));
}

static ULONG PipeWrite_(PIPE *const pipe, VOID const *const src, ULONG const bytes)
{
    if ((bytes == 0UL) || (src == NULL))
    {
        return (0UL);
    }

    PipeRequire_(kMutexLock(&pipe->lock, RK_WAIT_FOREVER));
    while ((pipe->readers != 0U) && kFIFOIsFull(&pipe->fifo))
    {
        PipeRequire_(kCondVarWait(&pipe->writable, &pipe->lock, RK_WAIT_FOREVER));
    }
    ULONG count = 0UL;
    if (pipe->readers != 0U)
    {
        count = kFIFOWrite(&pipe->fifo, src, bytes);
        PipeWake_(&pipe->readable);
    }
    PipeRequire_(kMutexUnlock(&pipe->lock));
    return (count);
}

static ULONG PipeRead_(PIPE *const pipe, VOID *const dst, ULONG const bytes)
{
    if ((bytes == 0UL) || (dst == NULL))
    {
        return (0UL);
    }

    PipeRequire_(kMutexLock(&pipe->lock, RK_WAIT_FOREVER));
    while ((pipe->writers != 0U) && kFIFOIsEmpty(&pipe->fifo))
    {
        PipeRequire_(kCondVarWait(&pipe->readable, &pipe->lock, RK_WAIT_FOREVER));
    }
    ULONG const count = kFIFORead(&pipe->fifo, dst, bytes);
    if (count != 0UL)
    {
        PipeWake_(&pipe->writable);
    }
    PipeRequire_(kMutexUnlock(&pipe->lock));
    return (count);
}

static VOID CheckFIFO_(VOID)
{
    RK_FIFO fifo;
    BYTE storage[RK_WORD_SIZE + 8U] K_ALIGN(RK_WORD_SIZE);
    BYTE input[] K_ALIGN(RK_WORD_SIZE) = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U};
    BYTE output[13] K_ALIGN(RK_WORD_SIZE);
    memset(storage, 0xFF, sizeof(storage));
    memset(output, 0xFF, sizeof(output));

#if (RK_CONF_ERR_CHECK == ON)
    Check_((RK_BOOL)(kFIFOInit(NULL, storage, 7UL) == RK_ERR_INVALID_PARAM),
           "NULL FIFO");
    Check_((RK_BOOL)(kFIFOInit(&fifo, NULL, 7UL) == RK_ERR_INVALID_PARAM),
           "NULL storage");
    Check_((RK_BOOL)(kFIFOInit(&fifo, storage, 0UL) == RK_ERR_INVALID_PARAM),
           "zero capacity");
    Check_((RK_BOOL)(kFIFOInit(&fifo, storage + 1U, 7UL) == RK_ERR_INVALID_PARAM),
           "unaligned storage");
#endif
    PipeRequire_(kFIFOInit(&fifo, storage + RK_WORD_SIZE, 7UL));
    Check_((RK_BOOL)(kFIFOIsEmpty(&fifo) && !kFIFOIsFull(&fifo)), "initial state");
    Check_((RK_BOOL)(kFIFORead(&fifo, output, sizeof(output)) == 0UL), "empty read");
#if (RK_CONF_ERR_CHECK == ON)
    Check_((RK_BOOL)(kFIFOWrite(&fifo, NULL, 3UL) == 0UL), "NULL source");
    Check_((RK_BOOL)(kFIFORead(&fifo, NULL, 3UL) == 0UL), "NULL destination");
#endif
    Check_((RK_BOOL)(kFIFOWrite(&fifo, input, 0UL) == 0UL), "zero write");
    Check_((RK_BOOL)(kFIFORead(&fifo, output, 0UL) == 0UL), "zero read");

    Check_((RK_BOOL)(kFIFOWrite(&fifo, input + 1U, 5UL) == 5UL), "first write");
    Check_((RK_BOOL)(kFIFORead(&fifo, output + 1U, 3UL) == 3UL), "first read");
    Check_((RK_BOOL)(kFIFOWrite(&fifo, input + 6U, 5UL) == 5UL), "wrapped write");
    Check_(kFIFOIsFull(&fifo), "full capacity usable");
    Check_((RK_BOOL)(kFIFOWrite(&fifo, input, 1UL) == 0UL), "full write");
    Check_((RK_BOOL)(kFIFORead(&fifo, output + 4U, 8UL) == 7UL), "wrapped short read");
    Check_(kFIFOIsEmpty(&fifo), "empty after drain");
    Check_((RK_BOOL)(memcmp(output + 1U, input + 1U, 10U) == 0), "byte order");
    Check_((RK_BOOL)((storage[RK_WORD_SIZE - 1U] == 0xFFU) &&
                     (storage[RK_WORD_SIZE + 7U] == 0xFFU) &&
                     (output[0] == 0xFFU) && (output[11] == 0xFFU)), "copy bounds");

    PipeRequire_(kFIFOInit(&fifo, storage, 1UL));
    Check_((RK_BOOL)(kFIFOWrite(&fifo, input + 1U, 10UL) == 1UL), "short write");
    Check_(kFIFOIsFull(&fifo), "single byte full");
    Check_((RK_BOOL)((kFIFORead(&fifo, output, 2UL) == 1UL) &&
                     (output[0] == input[1])), "single byte read");
    Check_(kFIFOIsEmpty(&fifo), "single byte empty");
}

RK_DECLARE_TASK(readerHandle, ReaderTask, readerStack, STACKSIZE)
RK_DECLARE_TASK(writerHandle, WriterTask, writerStack, STACKSIZE)

static PIPE pipe;
static BYTE pipeStorage[5] K_ALIGN(RK_WORD_SIZE);
static PIPE brokenPipe;
static BYTE brokenStorage[1] K_ALIGN(RK_WORD_SIZE);
static PIPE unreadPipe;
static BYTE unreadStorage[1] K_ALIGN(RK_WORD_SIZE);
static BYTE const stream[] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U};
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
    PipeInit_(&pipe, pipeStorage, sizeof(pipeStorage), 1U, 1U);
    PipeInit_(&brokenPipe, brokenStorage, sizeof(brokenStorage), 2U, 1U);
    PipeInit_(&unreadPipe, unreadStorage, sizeof(unreadStorage), 0U, 1U);
    PipeRequire_(kTaskInit(&readerHandle, ReaderTask, RK_NO_ARGS, "reader",
                           readerStack, STACKSIZE, 2U, RK_PREEMPT));
    PipeRequire_(kTaskInit(&writerHandle, WriterTask, RK_NO_ARGS, "writer",
                           writerStack, STACKSIZE, 5U, RK_PREEMPT));
}

VOID WriterTask(VOID *args)
{
    RK_UNUSEARGS
    Check_(PipeIsBroken_(&unreadPipe), "writer without a reader");
    Check_((RK_BOOL)(PipeWrite_(&unreadPipe, stream, 1UL) == 0UL),
           "broken pipe rejects write even with space");
    Check_(kFIFOIsEmpty(&unreadPipe.fifo), "broken pipe remains empty");
    PipeDetachWriter_(&unreadPipe);
    Check_((RK_BOOL)(!PipeIsBroken_(&unreadPipe)), "no connected endpoints");

    Check_((RK_BOOL)(readerHandle->waitingQueuePtr == &pipe.readable.waitingQueue),
           "reader suspended on empty pipe");
    ULONG sent = 0UL;
    while (sent < sizeof(stream))
    {
        ULONG const count = PipeWrite_(&pipe, stream + sent, sizeof(stream) - sent);
        Check_((RK_BOOL)((count != 0UL) && (count <= sizeof(pipeStorage))), "pipe write count");
        sent += count;
    }
    PipeDetachWriter_(&pipe);

    Check_((RK_BOOL)(PipeWrite_(&brokenPipe, stream, 1UL) == 1UL),
           "fill pipe with connected readers");
    Check_((RK_BOOL)(PipeWrite_(&brokenPipe, stream + 1U, 1UL) == 0UL),
           "blocked write ends when last reader detaches");
    Check_(PipeIsBroken_(&brokenPipe), "broken while writer remains connected");
    PipeDetachWriter_(&brokenPipe);
    brokenWriterDone = RK_TRUE;

    while (!reconnectGo)
    {
        kSleep(1UL);
    }
    PipeAttachWriter_(&brokenPipe);
    Check_((RK_BOOL)(PipeWrite_(&brokenPipe, stream + 1U, 1UL) == 1UL),
           "writer resumes after reattachment");
    PipeDetachWriter_(&brokenPipe);
    while (1)
    {
        kSleep(RK_MS_TO_TICKS(1000UL));
    }
}

VOID ReaderTask(VOID *args)
{
    RK_UNUSEARGS
    BYTE received[sizeof(stream)];
    ULONG count = PipeRead_(&pipe, received, 3UL);
    Check_((RK_BOOL)(count == 3UL), "initial pipe read");

    RK_TICK const deadline = K_TICK_ADD(kTickGet(), RK_MS_TO_TICKS(1000UL));
    while (writerHandle->waitingQueuePtr != &pipe.writable.waitingQueue)
    {
        Check_((RK_BOOL)(!K_TICK_EXPIRED(deadline)), "writer suspended on full pipe");
        kSleep(1UL);
    }

    ULONG total = count;
    while (total < sizeof(received))
    {
        count = PipeRead_(&pipe, received + total, sizeof(received) - total);
        Check_((RK_BOOL)((count != 0UL) && (count <= sizeof(pipeStorage))), "pipe read count");
        total += count;
    }
    Check_((RK_BOOL)(memcmp(received, stream, sizeof(stream)) == 0), "pipe byte order");
    Check_(kFIFOIsEmpty(&pipe.fifo), "pipe drained");
    Check_((RK_BOOL)(PipeRead_(&pipe, received, 1UL) == 0UL), "end of stream");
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
    Check_((RK_BOOL)((PipeRead_(&brokenPipe, received, 1UL) == 1UL) &&
                     (received[0] == stream[0])), "buffered data survives detachment");
    Check_((RK_BOOL)((PipeRead_(&brokenPipe, received, 1UL) == 1UL) &&
                     (received[0] == stream[1])), "reader resumes after reattachment");
    Check_((RK_BOOL)(PipeRead_(&brokenPipe, received, 1UL) == 0UL),
           "end of stream after reattached writer detaches");
    PipeDetachReader_(&brokenPipe);
    printf("FP PASS byte FIFO and blocking pipe\r\n");
    while (1)
    {
        kSleep(RK_MS_TO_TICKS(1000UL));
    }
}
