/* SPDX-License-Identifier: Apache-2.0 */
/* QEMU partition and dynamic object regression. */
#include <kapi.h>
#include <kstring.h>
#include <stdio.h>

RK_DECLARE_TASK(testHandle, TestTask, testStack, 384U)

typedef struct
{
    ULONG value;
    ULONG guard;
} TestBlock;

static RK_MEM_PARTITION partition;
static RK_MEM_PARTITION single;
static RK_DECLARE_MEM_POOL(TestBlock, blocks, 3U)
#if (RK_CONF_ERR_CHECK == ON)
static TestBlock foreign;
#endif
static ULONG words[2];

static VOID Check_(RK_BOOL const ok, UINT const line)
{
    if (!ok)
    {
        printf("MP FAIL line %u\r\n", line);
        while (1) { }
    }
}

#define CHECK(expr) Check_((RK_BOOL)(expr), __LINE__)

static VOID CheckPartitions_(VOID)
{
    CHECK(kMemPartitionInit(&partition, &blocks, 0UL, 3UL) == RK_ERR_INVALID_PARAM);
    CHECK(kMemPartitionInit(&partition, &blocks, 4UL, 0UL) == RK_ERR_INVALID_PARAM);
    CHECK(kMemPartitionInit(&partition, (BYTE *)&blocks + 1, 4UL, 1UL) ==
          RK_ERR_INVALID_PARAM);
    CHECK(kMemPartitionInit(&partition, &blocks, RK_ULONG_MAX, 1UL) ==
          RK_ERR_INVALID_PARAM);
    CHECK(kMemPartitionInit(&partition, &blocks,
                            RK_ULONG_MAX - (RK_WORD_SIZE - 1UL), 1UL) ==
          RK_ERR_INVALID_PARAM);
    CHECK(kMemPartitionInit(&partition, &blocks, 5UL,
                            RK_ULONG_MAX / sizeof(TestBlock) + 1UL) ==
          RK_ERR_INVALID_PARAM);
    CHECK(partition.init == RK_FALSE && blocks[0].value == 0UL);

    CHECK(kMemPartitionInit(&single, &words, 5UL, 1UL) == RK_ERR_SUCCESS);
    CHECK(single.blkSize == sizeof(words));
    CHECK(kMemPartitionAlloc(&single) == words);
    CHECK(single.freeListPtr == NULL && kMemPartitionAlloc(&single) == NULL);
    CHECK(kMemPartitionFree(&single, words) == RK_ERR_SUCCESS);
#if (RK_CONF_ERR_CHECK == ON)
    CHECK(kMemPartitionFree(&single, words) == RK_ERR_MEM_FREE);
#endif
    CHECK(kMemPartitionAlloc(&single) == words);
    CHECK(kMemPartitionFree(&single, words) == RK_ERR_SUCCESS);

    CHECK(kMemPartitionInit(&partition, &blocks, sizeof(blocks[0]), 3UL) ==
          RK_ERR_SUCCESS);
    CHECK(partition.blkSize == sizeof(TestBlock) && partition.nFreeBlocks == 3UL);
    for (ULONG i = 0UL; i < 3UL; i++)
    {
        BYTE *nextPtr;
        RK_MEMCPY(&nextPtr, &blocks[i], sizeof(nextPtr));
        CHECK(nextPtr == ((i == 2UL) ? NULL : (BYTE *)&blocks[i + 1UL]));
        TestBlock *const blockPtr = kMemPartitionAlloc(&partition);
        CHECK(blockPtr == &blocks[i]);
        blockPtr->value = i;
        blockPtr->guard = 0x12345678UL;
    }
    CHECK(kMemPartitionAlloc(&partition) == NULL && partition.nFreeBlocks == 0UL);
    CHECK(kMemPartitionFree(&partition, &blocks[1]) == RK_ERR_SUCCESS);
    CHECK(kMemPartitionFree(&partition, &blocks[0]) == RK_ERR_SUCCESS);
#if (RK_CONF_ERR_CHECK == ON)
    CHECK(kMemPartitionFree(&partition, &blocks[1]) == RK_ERR_MEM_FREE);
    CHECK(kMemPartitionFree(&partition, &foreign) == RK_ERR_MEM_FREE);
    CHECK(kMemPartitionFree(&partition, (BYTE *)&blocks + 1) == RK_ERR_MEM_FREE);
    CHECK(kMemPartitionFree(&partition, &blocks[2].guard) == RK_ERR_MEM_FREE);
    CHECK(kMemPartitionFree(&partition, &blocks[3]) == RK_ERR_MEM_FREE);
#endif
    CHECK(partition.nFreeBlocks == 2UL && blocks[2].value == 2UL);
    CHECK(kMemPartitionAlloc(&partition) == &blocks[0]);
    CHECK(kMemPartitionAlloc(&partition) == &blocks[1]);
    CHECK(partition.freeListPtr == NULL);
    for (ULONG i = 0UL; i < 3UL; i++)
    {
        CHECK(blocks[i].guard == 0x12345678UL);
        CHECK(kMemPartitionFree(&partition, &blocks[i]) == RK_ERR_SUCCESS);
    }
}

static VOID Callout_(VOID *argsPtr)
{
    (void)argsPtr;
}

static VOID CheckObjects_(VOID)
{
    static RK_SEMAPHORE foreignSema;
    static RK_MRM_BUF buffers[2];
    static ULONG payloads[2];
    static ULONG mailboxWord;
    static ULONG broadcastWord;
    RK_SEMAPHORE_HANDLE semas[RK_CONF_DYNAMIC_SEMAPHORES_MAX];
    RK_SEMAPHORE_HANDLE extraPtr = &foreignSema;
    CHECK(kSemaphoreDestroy(&extraPtr) == RK_ERR_MEM_FREE && extraPtr == &foreignSema);

    for (ULONG round = 0UL; round < 64UL; round++)
    {
        RK_MUTEX_HANDLE mutexPtr;
        RK_SLEEP_QUEUE_HANDLE sleepqPtr;
        RK_MAILBOX_HANDLE mailboxPtr;
        RK_BROADCAST_MESG_HANDLE broadcastPtr;
        RK_TIMER_HANDLE timerPtr;
        RK_MRM_HANDLE mrmPtr;

        CHECK(kSemaphoreCreate(&extraPtr, 2U, 1U, RK_WAIT_FIFO) == RK_ERR_INVALID_PARAM);
        CHECK(extraPtr == NULL);
        for (ULONG i = 0UL; i < RK_CONF_DYNAMIC_SEMAPHORES_MAX; i++)
        {
            CHECK(kSemaphoreCreate(&semas[i], 1U, 2U, RK_WAIT_FIFO) == RK_ERR_SUCCESS);
            CHECK(semas[i]->value == 1U && semas[i]->init == RK_TRUE);
            if (i > 0UL)
            {
                CHECK((UINTPTR)semas[i] - (UINTPTR)semas[i - 1UL] == sizeof(RK_SEMAPHORE));
            }
        }
        CHECK(kSemaphoreCreate(&extraPtr, 1U, 2U, RK_WAIT_FIFO) == RK_ERR_MEM_EMPTY);
        CHECK(extraPtr == NULL);
        for (ULONG i = RK_CONF_DYNAMIC_SEMAPHORES_MAX; i > 0UL; i--)
        {
            CHECK(kSemaphoreDestroy(&semas[i - 1UL]) == RK_ERR_SUCCESS);
            CHECK(semas[i - 1UL] == NULL);
        }

        CHECK(kMutexCreate(&mutexPtr, RK_PRIO_INHERITANCE, RK_NO_CEILING) == RK_ERR_SUCCESS);
        CHECK(kSleepQueueCreate(&sleepqPtr, RK_WAIT_FIFO) == RK_ERR_SUCCESS);
        CHECK(kMailboxCreate(&mailboxPtr, &mailboxWord, 1UL, NULL) == RK_ERR_SUCCESS);
        CHECK(kBroadcastMesgCreate(&broadcastPtr, &broadcastWord, 1UL,
                                  RK_BROADCAST_MESG_PRIO_CEILING_NONE) == RK_ERR_SUCCESS);
        CHECK(kTimerCreate(&timerPtr, 0UL, 10000UL, Callout_, NULL,
                           RK_TIMER_ONESHOT) == RK_ERR_SUCCESS);
        CHECK(kMRMCreate(&mrmPtr, buffers, (BYTE *)&payloads + 1, 2UL, 1UL) ==
              RK_ERR_INVALID_PARAM && mrmPtr == NULL);
        CHECK(kMRMCreate(&mrmPtr, buffers, &payloads, 2UL, 1UL) == RK_ERR_SUCCESS);

        CHECK(kMRMDestroy(&mrmPtr) == RK_ERR_SUCCESS && mrmPtr == NULL);
        CHECK(kTimerDestroy(&timerPtr) == RK_ERR_SUCCESS && timerPtr == NULL);
        CHECK(kBroadcastMesgDestroy(&broadcastPtr) == RK_ERR_SUCCESS && broadcastPtr == NULL);
        CHECK(kMailboxDestroy(&mailboxPtr) == RK_ERR_SUCCESS && mailboxPtr == NULL);
        CHECK(kSleepQueueDestroy(&sleepqPtr) == RK_ERR_SUCCESS && sleepqPtr == NULL);
        CHECK(kMutexDestroy(&mutexPtr) == RK_ERR_SUCCESS && mutexPtr == NULL);
    }
}

int main(void)
{
    kCoreInit();
    kInit();
    while (1) { }
}

VOID kApplicationInit(VOID)
{
    CHECK(kTaskInit(&testHandle, TestTask, RK_NO_ARGS, "partition", testStack,
                    384U, 1U, RK_PREEMPT) == RK_ERR_SUCCESS);
    CHECK(kObjPartitionsInit() == RK_ERR_SUCCESS);
}

VOID TestTask(VOID *argsPtr)
{
    (void)argsPtr;
    CheckPartitions_();
    CheckObjects_();
    printf("MP PASS partitions and dynamic objects\r\n");
    while (1)
    {
        (void)kSleep(RK_MS_TO_TICKS(1000UL));
    }
}
