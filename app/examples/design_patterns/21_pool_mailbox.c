/* Transfer ownership of a sensor frame through a single-slot mailbox.
 *
 * The producer fills an allocated block in place. The mailbox copies only
 * its address. A successful send transfers ownership, so the producer must
 * stop using the block. On failure the producer returns it to the pool.
 * The consumer frees each received block after processing it.
 *
 * Use send and receive for this handoff. Overwriting a pending pointer
 * would lose the only reference to its block.
 */
#define DEMO_NAME "21_pool_mailbox"
#include "demo.h"

#define BLOCK_COUNT 2U
#define SAMPLE_COUNT 16U

typedef struct
{
    ULONG sequence;
    ULONG samples[SAMPLE_COUNT];
} SENSOR_FRAME;

DECLARE_TASK(ProducerTask, producer)
DECLARE_TASK(ConsumerTask, consumer)
static RK_MEM_PARTITION framePool;
static RK_DECLARE_MEM_POOL(SENSOR_FRAME, frames, BLOCK_COUNT)
static RK_MAILBOX frameBox;
static SENSOR_FRAME *pendingFrame;

static RK_ERR SendFrame(ULONG sequence, RK_TICK timeout)
{
    SENSOR_FRAME *frame = kMemPartitionAlloc(&framePool);
    DesignPattCheck(frame != NULL, "allocate sensor frame");

    frame->sequence = sequence;
    for (ULONG i = 0UL; i < SAMPLE_COUNT; ++i)
        frame->samples[i] = sequence * 100UL + i;

    DesignPattLog("send frame=%lu block=%p", sequence, (void *)frame);
    /* Pass the address of the pointer so the mailbox copies one word. */
    RK_ERR err = kMailboxSend(&frameBox, &frame, timeout);
    if (err != RK_ERR_SUCCESS)
        DesignPattRequire(kMemPartitionFree(&framePool, frame), "return unsent frame");
    return err;
}

VOID ProducerTask(VOID *args)
{
    (void)args;
    /* The producer runs first. One block fills the slot while the other
     * lets us exercise the full-mailbox path and retry the second frame. */
    DesignPattRequire(SendFrame(1UL, RK_NO_WAIT), "queue first frame");
    DesignPattCheck(SendFrame(2UL, RK_NO_WAIT) == RK_ERR_BUFFER_FULL,
                    "second frame rejected while slot is full");
    DesignPattLog("mailbox full, returned unsent block");

    /* The consumer takes frame 1 and admits the waiting sender. */
    DesignPattRequire(SendFrame(2UL, RK_WAIT_FOREVER), "retry second frame");
    DemoPark();
}

VOID ConsumerTask(VOID *args)
{
    (void)args;
    for (ULONG sequence = 1UL; sequence <= 2UL; ++sequence)
    {
        SENSOR_FRAME *frame;
        DesignPattRequire(kMailboxRecv(&frameBox, &frame, RK_WAIT_FOREVER), "receive frame");
        DesignPattCheck(frame == &frames[0] || frame == &frames[1], "pool block address");
        DesignPattCheck(frame->sequence == sequence, "frame order");
        for (ULONG i = 0UL; i < SAMPLE_COUNT; ++i)
            DesignPattCheck(frame->samples[i] == sequence * 100UL + i, "sample value");

        DesignPattLog("received frame=%lu block=%p", sequence, (void *)frame);
        DesignPattRequire(kMemPartitionFree(&framePool, frame), "return consumed frame");
    }

    RK_QUERY_INFO info;
    DesignPattRequire(kMemPartitionQuery(&framePool, &info), "query frame pool");
    DesignPattLog("free blocks=%lu/%u", info.data.memPartition.nFreeBlocks, BLOCK_COUNT);
    DesignPattCheck(info.data.memPartition.nFreeBlocks == BLOCK_COUNT, "all blocks returned");
    DemoPass();
    DemoPark();
}

VOID kApplicationInit(VOID)
{
    INIT_TASK(ProducerTask, producer, 3U);
    INIT_TASK(ConsumerTask, consumer, 5U);
    DesignPattRequire(kMemPartitionInit(&framePool, &frames, sizeof(frames[0]), BLOCK_COUNT),
                      "kMemPartitionInit");
    DesignPattRequire(kMailboxInit(&frameBox, &pendingFrame, 1UL, consumerHandle),
                      "kMailboxInit");
}
