/* SPDX-License-Identifier: Apache-2.0 */
/******************************************************************************/
/**                                                                           */
/** RK0 - The Embedded Real-Time Kernel '0'                                   */
/**                                                                           */
/** VERSION: V0.95.0  | www.rkernel0.org                                      */
/**                                                                           */
/** You may obtain a copy of the License at :                                 */
/** http://www.apache.org/licenses/LICENSE-2.0                                */
/**                                                                           */
/******************************************************************************/

#ifndef RK_OBJS_H
#define RK_OBJS_H

#ifdef __cplusplus
extern "C" {
#endif
struct RK_STRUCT_RING_BUFFER
{
    BYTE *bufPtr;
    ULONG capacity;
    ULONG used;
    ULONG writePos;
    ULONG readPos;
} K_ALIGN(4);
struct  RK_STRUCT_TIMEOUT_NODE
{
    struct RK_STRUCT_TIMEOUT_NODE *nextPtr;
    struct RK_STRUCT_TIMEOUT_NODE *prevPtr;
    volatile struct RK_STRUCT_TIMEOUT_NODE **listRefPtr;
    UINT timeoutType;
    RK_TICK timeout;
    RK_TICK dtick;
    UINTPTR waitInfo;    /* object-specific wake context: tag or address */
} K_ALIGN(4);

struct RK_STRUCT_LIST_NODE
{
    struct RK_STRUCT_LIST_NODE *nextPtr;
    struct RK_STRUCT_LIST_NODE *prevPtr;
} K_ALIGN(4);

struct RK_STRUCT_LIST
{
    struct RK_STRUCT_LIST_NODE listDummy;
    ULONG size;
} K_ALIGN(4);

struct RK_OBJ_TCB;

#if (RK_CONF_DYNAMIC_TASK == ON)
struct RK_STRUCT_DYNAMIC_TASK_ATTR
{
    RK_TASKENTRY taskFunc;
    VOID *argsPtr;
    CHAR *taskName;
    RK_PRIO priority;
    RK_OPTION preempt;
    RK_MEM_PARTITION *stackMemPtr;
} K_ALIGN(4);
#endif

struct  RK_OBJ_TCB
{
    /* --- dont change begin --- */
    UINT *sp;
    RK_TASK_STATUS status;
    ULONG runCnt;
    UINT savedLR;
    RK_STACK *stackBufPtr;
    CHAR taskName[RK_OBJ_MAX_NAME_LEN];
    ULONG stackSize;
    RK_TID tid; /* System-defined task ID */

    /*priority range: 0...31, highest to lowest */
    RK_PRIO priority;    /* Effective priority (in-use) */
    RK_PRIO prioNominal; /* Nominal assigned  priority  */
    ULONG preempt;       /* 1 if task is preemptable, 0 if not (exceptional) */
    ULONG schLock;       /* Scheduler lock depth owned */
    RK_BOOL init;
    RK_BOOL yield;         /* Voluntary dispatch pending until PendSV */
    /* --- dont change end --- */

    /* Resume requests received whilst not self-suspended. */
    ULONG lostSignals;

#if (RK_CONF_SLEEP_RELEASE == ON)
    /* Phase reference maintained by kSleepRelease(). */
    RK_TICK wakeTime;
#endif
#if ((RK_CONF_SLEEP_RELEASE == ON) || (RK_CONF_SLEEP_UNTIL == ON))
    /* Number of periodic releases that overran their deadline. */
    ULONG overrunCount;
#endif
    /*
    this flag is only true when a bounded waiting expires
    not for sleep timers
    */
    RK_BOOL timeOut;

    /* Event Flags */
    RK_TASK_EVENT flagsCurr; /* events signalled to this task */
    RK_OPTION flagsOpt;  /* a task expects ANY or ALL of */
    RK_TASK_EVENT flagsReq;  /* the events set here */


#if (RK_CONF_BROADCAST_MESG == ON)
    struct RK_OBJ_BROADCAST_MESG *broadcastCeilingPtr;
    struct RK_OBJ_BROADCAST_MESG *broadcastWaitingPtr;
    UINT broadcastMinReceivers;
#endif

#if (RK_CONF_ASYNCH_MESG == ON)
    RK_MESG_ENDPOINT *mesgEndpointPtr;
#endif /* RK_CONF_ASYNCH_MESG */

#if (RK_CONF_SYNCH_MESG == ON)
    /* At most one server binding and one retained outgoing transaction. */
    struct RK_STRUCT_LIST channelList;
    struct RK_OBJ_CHANNEL *waitingChannelPtr;
#endif

#if (RK_CONF_MAILBOX == ON)
    struct RK_STRUCT_LIST ownedMailboxList;
    RK_MAILBOX *waitingMailboxPtr;
#endif

#if (RK_CONF_MUTEX == ON)
    struct RK_OBJ_MUTEX *waitingForMutexPtr;
    struct RK_STRUCT_LIST ownedMutexList;
#endif

#if (RK_CONF_BARRIER == ON)
    struct RK_OBJ_BARRIER *barrierCeilingPtr;
#endif

    RK_LIST *waitingQueuePtr;
    /* Valid while waitingQueuePtr is non-NULL; used on priority changes. */
    RK_OPTION waitingQueueOrder;
    struct RK_STRUCT_TIMEOUT_NODE timeoutNode;
    struct RK_STRUCT_LIST_NODE tcbNode;

} K_ALIGN(4);

struct RK_STRUCT_RUNTIME
{
    volatile RK_TICK globalTick;
    volatile UINT nWraps;
} K_ALIGN(4);

struct RK_OBJ_MEM_PARTITION
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    UINT init;
    BYTE *freeListPtr;
    BYTE *poolPtr;
    ULONG blkSize;
    ULONG nMaxBlocks;
    ULONG nFreeBlocks;
    struct RK_STRUCT_LIST waitingQueue;
#if (RK_CONF_ASYNCH_MESG == ON)
    /* Optional ceiling applied to tasks owning messages from this pool. */
    RK_PRIO mesgPrioCeiling;
    RK_BOOL mesgPrioCeilingEnabled;
#endif
} K_ALIGN(4);

#if (RK_CONF_CALLOUT_TIMER == ON)
struct RK_OBJ_TIMER
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    UINT reload;
    UINT init;
    RK_TICK phase;
    RK_TICK period;
    RK_TICK nextTime;
    RK_TIMER_CALLOUT funPtr;
    VOID *argsPtr;
    struct RK_STRUCT_TIMEOUT_NODE timeoutNode;
} K_ALIGN(4);
#endif

#if (RK_CONF_SEMAPHORE == ON)

struct RK_OBJ_SEMAPHORE
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    UINT init;
    UINT value;
    UINT maxValue;
    RK_OPTION waitOrder;
    struct RK_STRUCT_LIST waitingQueue;
} K_ALIGN(4);

#endif

#if (RK_CONF_MUTEX == ON)

struct RK_OBJ_MUTEX
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    UINT lock;
    UINT init;
    UINT protocol;
    RK_PRIO mutexPrioCeiling;
    struct RK_STRUCT_LIST waitingQueue;
    struct RK_OBJ_TCB *ownerPtr;
    struct RK_STRUCT_LIST_NODE mutexNode;
} K_ALIGN(4);
#endif

#if (RK_CONF_SLEEP_QUEUE == ON)

struct RK_OBJ_SLEEP_QUEUE
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    struct RK_STRUCT_LIST waitingQueue;
    UINT init;
    RK_OPTION waitOrder;
    /* Wake requests received whilst the waiting queue is empty. */
    ULONG lostSignals;
} K_ALIGN(4);

#endif /* RK_CONF_SLEEP_QUEUE */

#if (RK_CONF_BARRIER == ON)

struct RK_OBJ_BARRIER
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    struct RK_STRUCT_LIST waitingQueue;
    UINT init;
    UINT parties;
    UINT arrived;
    UINT generation;
    RK_PRIO barrierPrioCeiling;
    RK_BOOL barrierPrioCeilingEnabled;
} K_ALIGN(4);

#endif /* RK_CONF_BARRIER */


#if (RK_CONF_MAILBOX == ON)
struct RK_OBJ_MAILBOX
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    RK_BOOL init;
    RK_TASK_HANDLE owner;
    struct RK_STRUCT_LIST_NODE ownerNode;
    struct RK_STRUCT_LIST waitingSenders;
    struct RK_STRUCT_LIST waitingReceivers;
    VOID *bufPtr;
    ULONG mesgWords;
    RK_BOOL full;
    ULONG nItems; /* Application-managed external list count. */
    RK_MAILBOX_CALLBACK sendNotifyCbk;
    RK_MAILBOX_CALLBACK recvNotifyCbk;
} K_ALIGN(4);
#endif

#if (RK_CONF_BROADCAST_MESG == ON)
struct RK_OBJ_BROADCAST_MESG
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    UINT init;
    struct RK_STRUCT_LIST waitingReceivers;
    struct RK_STRUCT_LIST waitingSenders;
    VOID *bufPtr;
    ULONG mesgWords;
    ULONG activeReceivers;
    UINT joinedTasks;
    UINT waitCalls;
    RK_PRIO prioCeiling;
    RK_BOOL prioCeilingEnabled;
} K_ALIGN(4);
#endif


#if (RK_CONF_ASYNCH_MESG == ON)
struct RK_OBJ_MESG_ENDPOINT
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    RK_BOOL init;
    RK_OPTION mode;
    RK_TASK_HANDLE task;
    struct RK_STRUCT_LIST mesgQueue;
    struct RK_STRUCT_LIST waitingReceivers;
    /* Scheduler scans owned messages for pool ceilings. */
    struct RK_STRUCT_LIST ownedMesgList;
    RK_TASK_HANDLE waitSenderPtr;
    RK_MESG **waitDestPtr;
    RK_MESG **allocDestPtr;
    RK_ERR waitStatus;
} K_ALIGN(4);

struct RK_OBJ_MESG
{
    struct RK_STRUCT_LIST_NODE mesgNode;
    struct RK_STRUCT_LIST_NODE ownerNode;
    RK_MEM_PARTITION *poolPtr;
    RK_TASK_HANDLE sender;
    RK_TASK_HANDLE receiver;
    RK_TASK_HANDLE owner;
    ULONG payloadBytes;
    RK_TID senderPid;
    RK_TID receiverPid;
    RK_MESG_STATE state;
    RK_OBJ_ID objID;
} K_ALIGN(4);
#endif /* RK_CONF_ASYNCH_MESG */

#if (RK_CONF_SYNCH_MESG == ON)
struct RK_STRUCT_CHANNEL_BINDING
{
    struct RK_STRUCT_LIST_NODE node;
    struct RK_OBJ_CHANNEL *channelPtr;
} K_ALIGN(4);

struct RK_OBJ_CHANNEL
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    UINT init;
    RK_OPTION mode;
    RK_TASK_HANDLE sender; /* Retained only through the current transaction. */
    RK_TASK_HANDLE receiver;
    struct RK_STRUCT_CHANNEL_BINDING senderRef;
    struct RK_STRUCT_CHANNEL_BINDING receiverBinding;
    RK_CHANNEL_STATE state;
    RK_BOOL receiverWaiting;
    VOID const *requestPtr;
    ULONG requestBytes;
    RK_ERR senderStatus;
    union data
    {
        struct send
        {
            VOID *recvPtr;
            ULONG capacity;
            ULONG *bytesPtr;
        } send;
        struct invocation
        {
            VOID *replyPtr;
            ULONG replyCapacity;
            ULONG *replyBytesPtr;
            ULONG callId;
            RK_PRIO acceptedPriority; /* Latched at accept and reply commit. */
        } invocation;
    } data;
} K_ALIGN(4);

struct RK_STRUCT_CHANNEL_ATTR
{
    VOID const *reqPtr;
    ULONG reqBytes;
    VOID *replyPtr;
    ULONG replyMaxBytes;
    ULONG *replyBytesPtr;
} K_ALIGN(4);

struct RK_STRUCT_CHANNEL_CALL_DATA
{
    RK_CHANNEL *channelPtr;
    ULONG callId;
    RK_TASK_HANDLE caller;
    VOID *reqPtr;
    VOID *replyPtr;
    ULONG reqBytes;
    ULONG replyMaxBytes;
} K_ALIGN(4);
#endif /* RK_CONF_SYNCH_MESG */

#if (RK_CONF_MRM == ON)

struct RK_OBJ_MRM_BUF
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    VOID *mrmData;
    ULONG nUsers; /* number of tasks using */
    RK_BOOL reserved;
} K_ALIGN(4);

struct RK_OBJ_MRM
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    struct RK_OBJ_MEM_PARTITION mrmMem; /* associated allocator */
    struct RK_OBJ_MEM_PARTITION mrmDataMem;
    struct RK_OBJ_MRM_BUF *currBufPtr; /* current buffer   */
    struct RK_OBJ_TCB *publisherHandle; /* Fixed owner for the MRM lifetime. */
    ULONG size;
    UINT init;
} K_ALIGN(4);

#endif /* RK_CONF_MRM */

/* Query snapshots contain values and counts; intrusive list links remain in
 * the live kernel objects. Only the union member selected by objID is valid. */
struct RK_STRUCT_QUERY_INFO
{
    RK_OBJ_ID objID;
    CHAR objName[RK_NAME_SIZE];
    VOID const *objPtr;
    union
    {
        struct
        {
            BYTE const *poolPtr;
            ULONG blkSize;
            ULONG nMaxBlocks;
            ULONG nFreeBlocks;
            ULONG waitingTasks;
#if (RK_CONF_ASYNCH_MESG == ON)
            RK_PRIO mesgPrioCeiling;
            RK_BOOL mesgPrioCeilingEnabled;
#endif
        } memPartition;
#if (RK_CONF_SEMAPHORE == ON)
        struct
        {
            UINT value;
            UINT maxValue;
            RK_OPTION waitOrder;
            ULONG waitingTasks;
        } semaphore;
#endif
#if (RK_CONF_MUTEX == ON)
        struct
        {
            UINT lock;
            RK_OPTION protocol;
            RK_PRIO mutexPrioCeiling;
            RK_TASK_HANDLE ownerPtr;
            ULONG waitingTasks;
        } mutex;
#endif
#if (RK_CONF_SLEEP_QUEUE == ON)
        struct
        {
            ULONG waitingTasks;
            RK_OPTION waitOrder;
            ULONG lostSignals;
        } sleepQueue;
#endif
#if (RK_CONF_BARRIER == ON)
        struct
        {
            UINT parties;
            UINT arrived;
            UINT generation;
            ULONG waitingTasks;
            RK_PRIO barrierPrioCeiling;
            RK_BOOL barrierPrioCeilingEnabled;
        } barrier;
#endif
#if (RK_CONF_MAILBOX == ON)
        struct
        {
            RK_TASK_HANDLE owner;
            VOID *bufPtr;
            ULONG mesgWords;
            RK_BOOL full;
            ULONG nItems;
            ULONG waitingSenders;
            ULONG waitingReceivers;
            RK_MAILBOX_CALLBACK sendNotifyCbk;
            RK_MAILBOX_CALLBACK recvNotifyCbk;
        } mailbox;
#endif
#if (RK_CONF_BROADCAST_MESG == ON)
        struct
        {
            VOID *bufPtr;
            ULONG mesgWords;
            ULONG waitingReceivers;
            ULONG waitingSenders;
            ULONG activeReceivers;
            UINT joinedTasks;
            UINT waitCalls;
            RK_PRIO prioCeiling;
            RK_BOOL prioCeilingEnabled;
        } broadcastMesg;
#endif
#if (RK_CONF_ASYNCH_MESG == ON)
        struct
        {
            RK_OPTION mode;
            RK_TASK_HANDLE task;
            ULONG queuedMessages;
            ULONG ownedMessages;
            ULONG waitingReceivers;
            RK_TASK_HANDLE waitSenderPtr;
            RK_BOOL waitingAllocation;
            RK_ERR waitStatus;
        } mesgEndpoint;
#endif
#if (RK_CONF_SYNCH_MESG == ON)
        struct
        {
            RK_OPTION mode;
            RK_CHANNEL_STATE state;
            RK_TASK_HANDLE sender;
            RK_TASK_HANDLE receiver;
            RK_BOOL receiverWaiting;
            VOID const *requestPtr;
            ULONG requestBytes;
            RK_ERR senderStatus;
            union
            {
                struct
                {
                    VOID *recvPtr;
                    ULONG capacity;
                    ULONG *bytesPtr;
                } send;
                struct
                {
                    VOID *replyPtr;
                    ULONG replyCapacity;
                    ULONG *replyBytesPtr;
                    ULONG callId;
                    RK_PRIO acceptedPriority;
                } invocation;
            } transfer;
        } channel;
#endif
#if (RK_CONF_CALLOUT_TIMER == ON)
        struct
        {
            RK_BOOL active;
            UINT reload;
            RK_TICK phase;
            RK_TICK period;
            RK_TICK nextTime;
            RK_TIMER_CALLOUT funPtr;
            VOID *argsPtr;
        } timer;
#endif
#if (RK_CONF_MRM == ON)
        struct
        {
            RK_TASK_HANDLE publisherHandle;
            RK_MRM_BUF const *currBufPtr;
            ULONG size;
            ULONG nMaxBuffers;
            ULONG nFreeBuffers;
            ULONG nFreeDataBlocks;
            ULONG currentUsers;
            RK_BOOL currentReserved;
        } mrm;
#endif
        struct
        {
            RK_TID tid;
            RK_TASK_STATUS status;
            RK_PRIO priority;
            RK_PRIO prioNominal;
            ULONG runCnt;
            ULONG lostSignals;
            ULONG preempt;
            ULONG schLock;
            ULONG stackSize;
            RK_BOOL timeOut;
            RK_TASK_EVENT flagsCurr;
            RK_TASK_EVENT flagsReq;
            RK_OPTION flagsOpt;
#if (RK_CONF_SLEEP_RELEASE == ON)
            RK_TICK wakeTime;
#endif
#if ((RK_CONF_SLEEP_RELEASE == ON) || (RK_CONF_SLEEP_UNTIL == ON))
            ULONG overrunCount;
#endif
        } task;
    } data;
} K_ALIGN(4);

#ifdef __cplusplus
}
#endif

#endif /* RK_OBJS_H */
