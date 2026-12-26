/**
 * KNOCK-COME with RK0 v0.95.0
 *  
 * @details
 *
 * Master -> Slave DATA and COME share one server-bound invocation channel.
 * Slave -> Master KNOCK is a latched, data-less task event; the slave never
 * initiates a blocking send. The reply to COME carries the pending item.
 *
 * Both tasks generate local activity through pseudo-random timeout guards.
 * The master deliberately sends one DATA after each KNOCK, then issues COME
 * on its next timeout guard. The slave disables its production guard while
 * a KNOCK is outstanding.
 *
 * No request pool, channel buffer, separate stimulus task, or shared
 * application data is required.
 *
 * Trace Studio (RK_CONF_TRACE=ON):
 *   list kipc
 *   hist KCome
 *   top
 *   hist task/Slave
 *   dump
 *
 * The channel supplies native CALL/ACCEPT/DONE trace records. The direct
 * task-event service does not supply an object-history record for KNOCK;
 * the optional logger (CONF_LOGGER=1) timestamps its post and observation.
 * Log records are asynchronous: use their tick fields, not their UART order.
 *
 * Master/slave priorities default to the original equal-priority setup.
 * Build with -DMASTER_PRIORITY=3U -DSLAVE_PRIORITY=9U to expose the slave's
 * invocation priority adoption and restoration in hist task/Slave.
 */

#include <kapi.h>
#include <logger.h>

#define STACKSIZE       256U
#ifndef MASTER_PRIORITY
#define MASTER_PRIORITY 1U
#endif
#ifndef SLAVE_PRIORITY
#define SLAVE_PRIORITY  1U
#endif
#define LOG_PRIORITY    5U

#define KC_KNOCK_EVENT      RK_EVENT_30
#define KC_CMD_MASTER_DATA  1UL
#define KC_CMD_COME         2UL

#define KC_MASTER_TIMEOUT_SPAN_MS 260UL
#define KC_SLAVE_TIMEOUT_SPAN_MS  220UL

typedef struct
{
    ULONG kind;
    ULONG value;
} KcSlaveCmd;

typedef struct
{
    ULONG sequence;
    ULONG value;
    ULONG lastMasterValue;
    ULONG producedAtMs;
} KcSlaveData;

RK_DECLARE_TASK(masterHandle, MasterTask, masterStack, STACKSIZE)
RK_DECLARE_TASK(slaveHandle, SlaveTask, slaveStack, STACKSIZE)

static RK_CHANNEL slaveChannel;

/* Fail even when NDEBUG disables K_ASSERT. */
static VOID Require(RK_BOOL const condition)
{
    if (condition == RK_FALSE)
    {
        for (;;)
            kErrHandler(RK_FAULT_APP_CRASH);
    }
}

static ULONG KcNextRand(ULONG *const statePtr)
{
    *statePtr = (*statePtr * 1103515245UL) + 12345UL;
    return *statePtr;
}

static RK_TICK KcRandomTimeout(ULONG *const statePtr, ULONG const spanMs)
{
    Require(spanMs != 0UL);

    ULONG const ms = KcNextRand(statePtr) % spanMs;

    /* Zero is an immediate guard, not a valid argument to RK_MS_TO_TICKS. */
    if (ms == 0UL)
        return RK_NO_WAIT;

    RK_TICK const ticks = RK_MS_TO_TICKS(ms);
    /* Keep positive guards positive even with floor conversion enabled. */
    return ticks == RK_NO_WAIT ? 1U : ticks;
}

/*
 * Every invocation needs request and reply storage at call time.
 * DATA returns an empty reply; COME returns exactly one KcSlaveData.
 * Both buffers belong to the master and remain live while it is blocked.
 */
static VOID MasterCall(ULONG const kind, ULONG const value)
{
    KcSlaveCmd const request = {kind, value};
    KcSlaveData reply = {0};
    ULONG replyBytes = 0UL;

    RK_CHANNEL_ATTR const attr = {
        .reqPtr        = &request,
        .reqBytes      = sizeof(request),
        .replyPtr      = &reply,
        .replyMaxBytes = sizeof(reply),
        .replyBytesPtr = &replyBytes
    };

    if (kind == KC_CMD_MASTER_DATA)
        logPost("MASTER -> SLAVE data=%lu t=%lu", value, (ULONG)kTickGet());
    else
    {
        Require(kind == KC_CMD_COME);
        logPost("MASTER -> SLAVE COME t=%lu", (ULONG)kTickGet());
    }

    RK_ERR const err = kChannelCall(&slaveChannel, &attr, RK_WAIT_FOREVER);
    Require(err == RK_ERR_SUCCESS);

    if (kind == KC_CMD_MASTER_DATA)
        Require(replyBytes == 0UL);
    else
    {
        Require(replyBytes == sizeof(reply));
        logPost("MASTER <- SLAVE seq=%lu val=%lu t=%lu", reply.sequence,
                reply.value, (ULONG)kTickGet());
        logPost("MASTER    lastMaster=%lu producedAt=%lums",
                reply.lastMasterValue, reply.producedAtMs);
    }
}

VOID MasterTask(VOID *args)
{
    (void)args;

    RK_BOOL knockPending = RK_FALSE;
    RK_BOOL sentAfterKnock = RK_FALSE;
    ULONG masterValue = 100UL;
    ULONG masterRand = 0x1234ABCDUL;

    for (;;)
    {
        RK_TASK_EVENT flags = 0UL;
        RK_TICK const timeout =
            KcRandomTimeout(&masterRand, KC_MASTER_TIMEOUT_SPAN_MS);

        RK_ERR const err = kEventGet(KC_KNOCK_EVENT, RK_EVENT_ANY, &flags,
                                     timeout);

        if (err == RK_ERR_SUCCESS)
        {
            Require((flags & KC_KNOCK_EVENT) != 0UL);
            Require(knockPending == RK_FALSE);
            knockPending = RK_TRUE;
            sentAfterKnock = RK_FALSE;
            logPost("MASTER <- KNOCK t=%lu", (ULONG)kTickGet());
            continue;
        }

        Require(err == RK_ERR_TIMEOUT || err == RK_ERR_FLAGS_NOT_MET);

        /* Exercise an ordinary DATA transfer even with a KNOCK pending. */
        if (knockPending && sentAfterKnock)
        {
            MasterCall(KC_CMD_COME, 0UL);
            knockPending = RK_FALSE;
            sentAfterKnock = RK_FALSE;
        }
        else
        {
            MasterCall(KC_CMD_MASTER_DATA, masterValue++);
            if (knockPending)
                sentAfterKnock = RK_TRUE;
        }
    }
}

VOID SlaveTask(VOID *args)
{
    (void)args;

    ULONG lastMasterValue = 0UL;
    ULONG dataSequence = 0UL;
    ULONG slaveValue = 1000UL;
    ULONG slaveRand = 0xC001D00DUL;
    RK_BOOL knockOutstanding = RK_FALSE;

    /* Only this task owns the pending item. Its validity is represented
       by knockOutstanding, so no separate slot-valid flag is needed. */
    KcSlaveData pending = {0};

    for (;;)
    {
        KcSlaveCmd request = {0};
        RK_CHANNEL_CALL_DATA call = {0};
        ULONG requestBytes = 0UL;

        RK_TICK const timeout = knockOutstanding
            ? RK_WAIT_FOREVER
            : KcRandomTimeout(&slaveRand, KC_SLAVE_TIMEOUT_SPAN_MS);

        RK_ERR const err = kChannelAccept(&slaveChannel, &call,
                                           &request, sizeof(request),
                                           &requestBytes, timeout);

        if (err == RK_ERR_SUCCESS)
        {
            Require(requestBytes == sizeof(request));

            if (request.kind == KC_CMD_MASTER_DATA)
            {
                lastMasterValue = request.value;
                Require(kChannelReply(&call, NULL, 0UL) == RK_ERR_SUCCESS);
            }
            else
            {
                Require(request.kind == KC_CMD_COME);
                Require(knockOutstanding == RK_TRUE);

                /* Reply commits the pending value and waits for the master's
                   receipt. Only then may the slave open another session. */
                Require(kChannelReply(&call, &pending, sizeof(pending)) ==
                        RK_ERR_SUCCESS);

                knockOutstanding = RK_FALSE;
            }

            continue;
        }

        /* Local production is enabled only in the no-outstanding-KNOCK state. */
        Require(knockOutstanding == RK_FALSE);
        Require(err == RK_ERR_TIMEOUT || err == RK_ERR_BUFFER_EMPTY);

        pending.sequence = ++dataSequence;
        pending.value = slaveValue;
        pending.lastMasterValue = lastMasterValue;
        pending.producedAtMs = kTickGetMs();
        slaveValue += 10UL;

        /* Publish the local state before notifying the master. */
        knockOutstanding = RK_TRUE;
        /* Timestamp the post attempt before kEventSet can wake Master.
           This is an application marker, not a kernel event-commit record. */
        logPost("SLAVE KNOCK post t=%lu seq=%lu",
                (ULONG)kTickGet(), pending.sequence);
        Require(kEventSet(masterHandle, KC_KNOCK_EVENT) == RK_ERR_SUCCESS);
    }
}

VOID kApplicationInit(VOID)
{
#if (RK_CONF_TRACE == ON)
    Require(kTraceInit() == RK_ERR_SUCCESS);
#endif

    Require(kTaskInit(&masterHandle, MasterTask, RK_NO_ARGS, "Master",
                      masterStack, STACKSIZE, MASTER_PRIORITY,
                      RK_PREEMPT) == RK_ERR_SUCCESS);

    Require(kTaskInit(&slaveHandle, SlaveTask, RK_NO_ARGS, "Slave",
                      slaveStack, STACKSIZE, SLAVE_PRIORITY,
                      RK_PREEMPT) == RK_ERR_SUCCESS);

    Require(kChannelInit(&slaveChannel, &slaveHandle, SYNCH_INVOCATION) ==
            RK_ERR_SUCCESS);

#if (RK_CONF_TRACE == ON)
    Require(kTraceNameObject(&slaveChannel, "KCome") == RK_ERR_SUCCESS);
#endif

    logInit(LOG_PRIORITY);
}

int main(void)
{
    (void)setvbuf(stdout, NULL, _IONBF, 0U);
    kCoreInit();
    kInit();
    while(1)
    {
        kErrHandler(RK_FAULT_APP_CRASH);

    }
}

