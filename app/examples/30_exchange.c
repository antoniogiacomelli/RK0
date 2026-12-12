/* SPDX-License-Identifier: Apache-2.0 */
#include <kapi.h>
#include <stdio.h>

#define STACK_WORDS 192U
#define START RK_EVENT_1
#define WAIT_TICKS 50UL

RK_DECLARE_TASK(controlHandle, ControlTask, controlStack, STACK_WORDS)
RK_DECLARE_TASK(lowHandle, ReceiveTask, lowStack, STACK_WORDS)
RK_DECLARE_TASK(firstHandle, ReceiveTask, firstStack, STACK_WORDS)
RK_DECLARE_TASK(secondHandle, ReceiveTask, secondStack, STACK_WORDS)
RK_DECLARE_TASK(otherHandle, OtherTask, otherStack, STACK_WORDS)

/* The first three test addresses collide in the Exchange hash table. */
static ULONG exchangeWords[(2U * RK_NTHREADS) + 1U];
static ULONG *const wordPtr = &exchangeWords[0];
static ULONG *const otherWordPtr = &exchangeWords[RK_NTHREADS];
static ULONG *const timeoutWordPtr = &exchangeWords[2U * RK_NTHREADS];
static ULONG *const terminatedWordPtr = &exchangeWords[1];
static UINT taskIds[] = {0U, 1U, 2U};
static ULONG results[3];
static UINT receiveOrder[3];
static UINT nReceived;
static ULONG otherResult;
static ULONG timeoutResult = 99UL;
static RK_ERR timeoutStatus;
static volatile RK_ERR irqPost;
#if (RK_CONF_ERR_CHECK == ON)
static volatile RK_ERR irqBlockingPend;
#endif
static volatile RK_ERR irqEmpty;
static volatile RK_BOOL irqDone;
static RK_MEM_PARTITION stackPool;
static RK_STACK spawnedStack[STACK_WORDS] K_ALIGN(8);

static VOID Park_(VOID)
{
    while (1)
        kSleep(1000UL);
}

static VOID Check_(RK_BOOL condition, CHAR const *message)
{
    if (!condition)
    {
        printf("EX FAIL %s\r\n", message);
        Park_();
    }
}

VOID ReceiveTask(VOID *args)
{
    UINT const id = *(UINT const *)args;
    kEventGet(START, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER);
    Check_(kExchangePend(wordPtr, &results[id], WAIT_TICKS) == RK_ERR_SUCCESS,
           "direct pend");
    receiveOrder[nReceived++] = id;
    Park_();
}

VOID OtherTask(VOID *args)
{
    RK_UNUSEARGS
    kEventGet(START, RK_EVENT_ANY, NULL, RK_WAIT_FOREVER);
    Check_(kExchangePend(otherWordPtr, &otherResult, RK_WAIT_FOREVER) == RK_ERR_SUCCESS,
           "other address");
    timeoutStatus = kExchangePend(timeoutWordPtr, &timeoutResult, 2UL);
    Park_();
}

static VOID TerminatedTask_(VOID *args)
{
    RK_UNUSEARGS
    ULONG value;
    kExchangePend(terminatedWordPtr, &value, WAIT_TICKS);
    Check_(RK_FALSE, "terminated waiter ran");
}

#if defined(QEMU_MACHINE_MICROBIT)
VOID POWER_CLOCK_IRQHandler(VOID)
#else
VOID GPIO_Handler(VOID)
#endif
{
    ULONG value = 0UL;
#if (RK_CONF_ERR_CHECK == ON)
    irqBlockingPend = kExchangePend(otherWordPtr, &value, RK_WAIT_FOREVER);
#endif
    irqPost = kExchangePost(otherWordPtr, 91UL);
    irqEmpty = kExchangePend(otherWordPtr, &value, RK_NO_WAIT);
    irqDone = RK_TRUE;
}

VOID ControlTask(VOID *args)
{
    RK_UNUSEARGS
    ULONG value = 99UL;
    Check_(kExchangePend(wordPtr, &value, RK_NO_WAIT) == RK_ERR_BUFFER_EMPTY &&
           value == 99UL, "empty read");
    Check_(kExchangePost(wordPtr, 7UL) == RK_ERR_SUCCESS, "stored post");
    Check_(kExchangePost(wordPtr, 8UL) == RK_ERR_BUFFER_FULL, "full Exchange");
    Check_(kExchangePend(wordPtr, &value, RK_NO_WAIT) == RK_ERR_SUCCESS &&
           value == 7UL && *wordPtr == 0UL, "stored receive clears slot");
#if (RK_CONF_ERR_CHECK == ON)
    Check_(kExchangePost(wordPtr, 0UL) == RK_ERR_INVALID_PARAM, "zero reserved");
    Check_(kExchangePend(wordPtr, wordPtr, RK_NO_WAIT) == RK_ERR_INVALID_PARAM,
           "aliased output");
    kSchLock();
    Check_(kExchangePend(wordPtr, &value, 1UL) == RK_ERR_TASK_INVALID_ST,
           "blocking while scheduler locked");
    kSchUnlock();
#endif

    kEventSet(lowHandle, START);
    kEventSet(firstHandle, START);
    kEventSet(secondHandle, START);
    kEventSet(otherHandle, START);
    RK_TCBQ const *const sharedBucketPtr = firstHandle->waitingQueuePtr;
    Check_(sharedBucketPtr != NULL && sharedBucketPtr == otherHandle->waitingQueuePtr,
           "different addresses in one bucket");
    Check_(kExchangePost(timeoutWordPtr, 44UL) == RK_ERR_SUCCESS && *timeoutWordPtr == 44UL,
           "stored post with unrelated waiters in the bucket");
    Check_(kExchangePend(timeoutWordPtr, &value, RK_NO_WAIT) == RK_ERR_SUCCESS &&
           value == 44UL, "receive stored post from a shared bucket");
    kSchLock();
    Check_(kExchangePost(wordPtr, 11UL) == RK_ERR_SUCCESS, "first direct post");
    Check_(kExchangePost(wordPtr, 22UL) == RK_ERR_SUCCESS, "second direct post before dispatch");
    Check_(kExchangePost(wordPtr, 33UL) == RK_ERR_SUCCESS, "third direct post before dispatch");
    Check_(*wordPtr == 0UL && nReceived == 0U, "direct posts reserved delivery");
    kSchUnlock();
    Check_(nReceived == 3U && receiveOrder[0] == 1U && receiveOrder[1] == 2U &&
           receiveOrder[2] == 0U, "priority and FIFO within priority");
    Check_(results[1] == 11UL && results[2] == 22UL && results[0] == 33UL && otherResult == 0UL,
           "post order and address isolation");

    *(volatile ULONG *)0xE000E100UL = 1UL;
    *(volatile ULONG *)0xE000E200UL = 1UL;
    RK_DSB
    RK_ISB
    *(volatile ULONG *)0xE000E180UL = 1UL;
#if (RK_CONF_ERR_CHECK == ON)
    Check_(irqBlockingPend == RK_ERR_INVALID_ISR_PRIMITIVE, "ISR cannot block");
#endif
    Check_(irqDone && irqPost == RK_ERR_SUCCESS && irqEmpty == RK_ERR_BUFFER_EMPTY &&
           otherResult == 91UL, "IRQ direct delivery");
    kSleep(5UL);
    Check_(timeoutStatus == RK_ERR_TIMEOUT && timeoutResult == 99UL, "timed waiter removed");
    Check_(kExchangePost(timeoutWordPtr, 41UL) == RK_ERR_SUCCESS && *timeoutWordPtr == 41UL,
           "post after timeout");

    RK_TASK_HANDLE dynamicHandle = NULL;
    RK_DYNAMIC_TASK_ATTR attr = {TerminatedTask_, RK_NO_ARGS, "Term", 3U, RK_PREEMPT, &stackPool};
    Check_(kMemPartitionInit(&stackPool, spawnedStack, sizeof(spawnedStack), 1UL) ==
           RK_ERR_SUCCESS, "stack pool");
    Check_(kTaskSpawn(&attr, &dynamicHandle) == RK_ERR_SUCCESS, "spawn timed waiter");
    Check_(dynamicHandle->waitingQueuePtr != NULL &&
           dynamicHandle->waitingQueuePtr != sharedBucketPtr, "waiter in a different bucket");
    Check_(kTaskTerminate(&dynamicHandle) == RK_ERR_SUCCESS && dynamicHandle == NULL,
           "terminate timed waiter");
    Check_(kExchangePost(terminatedWordPtr, 55UL) == RK_ERR_SUCCESS && *terminatedWordPtr == 55UL,
           "post after termination");
    kSleep(WAIT_TICKS + 1UL);
    printf("EX PASS Exchange\r\n");
    Park_();
}

VOID kApplicationInit(VOID)
{
    kTaskInit(&lowHandle, ReceiveTask, &taskIds[0], "Low",
              lowStack, STACK_WORDS, 8U, RK_PREEMPT);
    kTaskInit(&firstHandle, ReceiveTask, &taskIds[1], "First",
              firstStack, STACK_WORDS, 2U, RK_PREEMPT);
    kTaskInit(&secondHandle, ReceiveTask, &taskIds[2], "Second",
              secondStack, STACK_WORDS, 2U, RK_PREEMPT);
    kTaskInit(&otherHandle, OtherTask, RK_NO_ARGS, "Other",
              otherStack, STACK_WORDS, 1U, RK_PREEMPT);
    kTaskInit(&controlHandle, ControlTask, RK_NO_ARGS, "Control",
              controlStack, STACK_WORDS, 12U, RK_PREEMPT);
}

int main(VOID)
{
    setvbuf(stdout, NULL, _IONBF, 0U);
    kCoreInit();
    kInit();
    return (0);
}
