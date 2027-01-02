# CHANGELOG

**1.0.0** (2027-01-02)

- Changed `RK_DECLARE_MESG_POOL_BUF` to declare typed message blocks and check
  their layout at compile time. Pass the address of the complete array to
  `kMesgPoolInit` and the size of one payload, excluding padding.
- Made `kMesgAlloc` reject plain memory partitions. `kMesgPayloadBytes` now
  reports the configured payload size.
- Added bounds checks to `_sbrk` for both heap growth and shrinkage.

**0.95.2** (2026-12-31)

- Fixed strict-aliasing and block validation issues in memory partitions, dynamic objects and MRM.
- Changed `RK_DECLARE_MEM_POOL` to declare typed arrays and check block sizes at compile time.

**0.95.1** (2026-12-29)

- Made PostProc mandatory in every build, including Thread-Metric. 
 
 
 
- Kept single-sleeper expiry in SysTick. PendSV now handles dispatch only.
- Mailboxes optimised.
- Enabled fault capture by default in QEMU unit tests. Added regression
  coverage for interrupts during PostProc execution and at its work wait.
 
**0.95.0** (2026-12-20)

- Unified object queries using `RK_QUERY_INFO` and `kQuery()`. Added Mailbox
  queries and the application-managed `nItems` field for linked message lists.
- Added a small driver model for: FIFO-backed TTY, hardware timer and watchdog. Implementations for STM32F103RB were created.

**0.94.0** (2026-12-19)

- Removed the public message queue service.
   
- Mailboxes are public; optionally with ownership. Public queues still
  can be composed using a Mailbox and lists; explained in the docbook.

- Exposed `RK_FIFO` as a raw-byte mechanism, as an application building block. Docbook explains how to compose pipes with cond vars. 
  
- Fixed transitive priority inheritance through active invocations when
  a task is both a server and a client.

**0.93.3** (2026-12-17)

- Moved task sleep and blocking timeout expiry out of SysTick into the PostProc
  system task. PendSV processes expirations when PostProc is blocked. Resource
  grants skip waiters whose deadlines have elapsed.
- Fixed `RK_MS_TO_TICKS()` to round every fractional tick up when
  `RK_CONF_ROUND_UP_MS_TO_TICKS` is enabled. Changed the default tick frequency
  from 1 kHz (1 ms) to 100 Hz (10 ms).
- Build-time clock overrides are optional. A core clock of zero selects the
  platform default.
- Enabled message-queue receive callback support by default. Applications
  still register callbacks explicitly with `kMesgQueueInstallRecvCbk()`.

**0.93.2** (2026-12-13)

- Removed Exchange mailboxes. No scenario found where benefits outweights 
  drawbacks of not following RK0 Comm model.

**0.93.1** (2026-12-12)

- Exchanges changed once again to a simple model that uses `ULONG` variables
  to pass a reference between tasks. The last by-copy design was not giving
  any real memory saving benefits. See the Docbook.

- With `RK_CONF_MESG_QUEUE_RECV_CALLBACK` enabled, `kMesgQueueInstallRecvCbk()`
  registers a callback that runs after each successful receive.

**0.93.0** (2026-12-09)

- Exchange Mailbox reintroduced.
- Extended the kernel trace console with `capture` for buffered RKTR frames,
  a task snapshot and retained histories, and added trace capture demos for
  QEMU and the Nucleo-F103RB.
- Included RK0 Trace Studio in `rk0-trace-viewer/` for serial capture, offline
  analysis and CSV export. See the [Trace Studio guide](docs/Trace-Viewer.md).

**0.92.0** (2026-11-12)


- Decoupled the application logger from message queues: the fixed record pool
  now feeds a private pointer ring, with task-event wakeups for its consumer.
  Added queue-disabled logger regressions and corrected the disabled logger stub.
- Added the independent `BroadcastMesg` service (`RK_CONF_BROADCAST_MESG`).
- Added queue-disabled broadcast regressions and migrated timeout/fanout tests.
- Created test 26_priority_withdrawal;
  . It verifies:
  .. Nominal 20→12 preserves effective priority 4.
  .. Withdrawal sequences 4→8→12 and 4→4→12.
  .. Actual preemption, ready scheduling, and priority wait order.
  .. H timing out while A is already ready or waiting. 

**0.91.1** (2026-11-09)


*Changes*

- Added fixed-pool exchange allocation
- Exchange and message-queue task broadcasts perform fanout inline under
  scheduler protection. Only multi-receiver ISR wakeups are deferred to
  `PostProcSysTask`, after delivery and timeout cancellation commit.
- Broadcast wakeups permit interrupts between individual receiver transitions.
- Simplified `kCondVarInit()`, prio waiting policy, PIP for mutexes.

**0.90.3** (2026-10-30)

*Bug Fix*

- Dynamic tasks now explicitly reject `kSleepRelease()`.

**0.90.2** (2026-10-28)

*Bug fixes*

- General finite timeout were risking accumulate when there was no
  ownership.
 FIX: Set deadline on wait. The system tick counter now advances through its _full unsigned range before
  wrapping_, keeping deadline arithmetic accurate across tasks acquiring
  a resource another is waiting on without ownership.


**0.90.1** (2026-10-10)

*Changes*

- `kExchangeQuery()` now has an optional fourth output for the number of
  waiting senders, alongside the stored pointer and waiting receiver count.
  Pass `NULL` for outputs that are not needed; at least one is required.
- Sleep Queues and tasks now have a `lostSignals` diagnostic counter for wake
  requests to empty queues and resume requests to non-suspended tasks. Counters
  start at zero on initialisation and appear in the trace console. Resume state
  checks also remain active when error checking is disabled. Lost resume signals
  return the positive `RK_ERR_TASK_NOT_SUSPENDED`.

- Each task may be bound as server to at most one synchronous channel.
  A second binding returns `RK_ERR_HAS_OWNER` regardless of mode. Destroy the
  existing channel before binding another; tasks may still send or call other
  servers while owning their own server channel.


**0.90.0** (2026-10-06)

*Changes*

- Synchronous channels now bind only their server:
  `kChannelInit(channel, &serverHandle, mode)`. Senders and callers need no
  binding; each operation uses the running task as its caller. Only the bound
  server may receive, accept, or reply.
- Each channel retains one transaction. Competing callers receive
  `RK_ERR_CHANNEL_BUSY`; pending and abandoned transactions retain their caller
  until completion. Server bindings must be destroyed before task termination.
- Channel-mode and asynchronous receive-endpoint restrictions apply to server
  bindings. Channel callers may use either asynchronous endpoint mode.
- Updated the DocBook and user manual for the channel API, application-owned
  asynchronous endpoints, and explicit FIFO or priority wait-queue policies.
  Examples and terminology use British spelling.


**0.85.0**
*Changes*
- Synch Message passing is now a kernel object to save RAM from TCBs (this change was being delayed)
  object RK_CHANNEL
- Asynchronous messaging now uses application-provided `RK_MESG_ENDPOINT`
  objects, leaving one pointer in each TCB. `kMesgEndpointInit(endpoint, task,
  mode)` binds send-only or send/receive state; task allocators must bind an
  endpoint. `kMesgEndpointDestroy()` detaches idle endpoints, and task
  termination detaches them automatically. Endpoint names are diagnostic labels.
- Semaphores and Condition/Sleep Queues are initialised with a chosen queue policy: FIFO or by Priority 


**0.84.0** (2026-09-27)

*Changes*

- Mutexes now also support Immediate Ceiling Priority
- A Classic Mailbox Exchange is optionally provided
- Minor add-ons on services like query for Memory Partition



**0.82.2** (2026-09-23)

*Changes*

* Made Sleep Release, Until and Busy optional services
* kconfig.h has optional features OFF by default
* Minimal application.c
  

**0.82.1 (2026-09-20)**

*Changes*

* Added support for Nucleo-F030R8

*Bug fixes*

* Message Queue direct copy when consumer was already pending would
  not wake waiting producers.


**0.82.0 (2026-09-18)**

*Changes*

* Added QEMU regression coverage for asynchronous-message priority ceilings,
  including blocked allocators, ownership transfer, and propagation through
  mutex priority inheritance.

* Added release-build regression coverage for blocking message allocation.

*Bug fixes*

* Fixed `kMesgAlloc()` output initialisation when error checking is disabled
  and restored rejection of blocking allocation before task dispatch.

* Preserved non-blocking ISR allocation from message pools with priority
  ceilings disabled, as documented by the public API.

* Added the missing message-size allocation error documentation and fault
  formatter name.


**0.81.0 (2026-09-15)**

*Changes*

* Added kTaskSelfSuspend() / kTaskResume() feature.

* Added public Thread-Metric benchmark build/run support for STM32F103RB and
  STM32F401RE targets under `benchmarks/`.

* Added a QEMU test for READY-queue repriority after inherited-priority boost
  and timeout restore.

* Added QEMU regression coverage and documentation for extended-rendezvous
  priority adoption and reply delivery.


**0.80.0 (2026-09-09)**

*Changes*

* Added the transitive mutex priority-inheritance QEMU testbench.

* Added wait-queue helpers that keep each task's current object wait queue up
  to date.

* Added QEMU tests for wait-queue repriority and async message priority
  ceilings.


* Added a public-qemu-benches target that runs the public benches and checks
  their PASS markers.

* Added CI runs for the public QEMU benches on ARMv7-M and ARMv6-M.

*Bug fixes*

* Fixed priority inheritance when a boosted mutex owner is blocked on another
  object.

* Fixed object wait-queue order after inherited priority changes and timeouts.

* Fixed async message priority ceilings: tasks above the ceiling cannot acquire
  from the pool, and accepted owners and waiters are boosted to the ceiling.

* Fixed the transitive priority-inheritance bench so it uses a real H -> M -> L
  mutex chain and has a PASS marker.

* Fixed async message ceiling coverage for send-time ownership transfer to the
  receiver.

* Fixed ceiling-enabled async message allocation from ISR context.

* Fixed public bench build flags so each bench enables the features it tests.

* Fixed a task-dependency build warning when message services are disabled.

**0.74.0 (2026-09-06)**

*Bug fix*

* Fixed priority handling on synchronous call-reply path.

**0.73.2 (2026-09-05)**

*Bug fixes*

* Fix semaphore initialisation guarded by error check.

**0.73.1 (2026-08-31)**

*Changes*

* MRM improvement. It no longer keeps interrupts disabled while copying 
  message payloads, and the reserved state prevents readers from observing
   a buffer being prepared for publish.

**0.72.0 (2026-08-19)**

*Changes*

* Added asynchronous direct-message pool priority ceilings through the
  `ceilingPrio` argument to `kMesgPoolInit()`. Tasks that own messages from a
  ceiling-enabled pool keep an effective priority no lower than the pool
  ceiling until ownership is transferred or the message is freed.

* Added `RK_MESG_PRIO_CEILING_NONE` for pools that do not need ceiling
  boosting.

**0.71.0 (2026-08-17)**

*Changes*

* Added pool-backed Asynchronous Direct Message support with `RK_MESG`,
  `kMesgEndpointInit()`, `kMesgPoolInit()`, timeout-aware
  `kMesgAlloc(poolPtr, mesgPtrPtr, timeout)`,
  `kMesgSend()`, `kMesgWait()`, `kMesgFree()`, `kMesgGetSenderHandle()`, and
  `kMesgGetSenderID()`. This feature requires `RK_CONF_MESG_QUEUE`.

* Extended Synchronous Message with client-server invocation through
  `RK_SYNCH_ATTR`, `kSynchMesgCall()` / `kSynchMesgInvoke()`,
  `kSynchMesgAccept()`, and `kSynchMesgReply()`.

* Enforced the per-task endpoint policy: a task may handle either
  Synchronous/Invocation messages or Asynchronous Direct Messages, not both.


**0.70.0 (2026-08-16)**

*Changes*

* Task roles were removed. There is no REGULAR/SERVER/RESOURCE\_MANAGER split
  in the scheduler or IPC API.

* Message Queues and Mboxes are plain buffered objects with no task owner or
  owner-priority adoption.

* Synchronous Message source/header/module naming completed: `krendezvous`
  became `ksynchmesg`, and CI now runs the `ksynchmesg` unit module.

* `RK_CONF_RENDEZVOUS` was replaced by `RK_CONF_SYNCH_MESG`.

* DocBook terminology was pruned to use Synchronous Message and the current
  `kSynchSendWait()` / `kSyncRecv()` API names.

**0.61.0 (2026-08-10)**

*Changes*

Single ownership rule takes effect only for blocking calls.

**0.60.0 (2026-08-09)**

*Changes*

* Dynamic creation and destruction APIs were added for non-task kernel objects
  behind `RK_CONF_DYNAMIC_OBJECTS`.

* Dynamic semaphores, mutexes, sleep queues, message queues, mailboxes, timers,
  and MRMs are backed by kernel-owned fixed memory partitions with per-object
  maximum counts configured in `kconfig.h`.

* `RK_INIT_OBJ_PARTITIONS` now provides the RK0 statement-style initialisation
  hook for all dynamic object partitions.

* Dynamic object APIs use typed handle aliases such as `RK_MUTEX_HANDLE`,
  `RK_SEMAPHORE_HANDLE`, and `RK_MESG_QUEUE_HANDLE`.

* Trace object registration now supports unregistering objects when dynamically
  allocated kernel objects are destroyed.

* Documentation now includes dynamic kernel object configuration, initialisation,
  API usage, and destruction rules.

* Rendezvous endpoints now define a maximum payload size at initialisation,
  while each send provides the actual byte count copied and each receive can
  report that copied byte count.

*Bug fixes*

* Dynamic object destruction clears the caller's handle on successful free and
  rejects invalid, active, or non-dynamic objects before releasing memory.

**0.52.0 (2026-08-08)**

*Changes*

* Channel no longer has an `RK_CHANNEL` kernel object. Calls target the server
  task handle, caller request metadata lives in the caller TCB, and accepted
  call data is copied into stack-local `RK_CALL_DATA`.

* Rendezvous no longer has an `RK_RENDEZVOUS` kernel object. The receiver task
  owns an implicit TCB-backed endpoint configured by
  `kRendezvousInit(taskHandle, mesgBytes)`.

* Rendezvous payload sizes must be nonzero and a multiple of 1 word,.

* Mailbox naming is now an alias over one-slot message queues, keeping the
  mailbox contract without a separate object type.

* Trace message-object listings now report registered message queues only;
  `list kipc` reports task-backed Channel and Rendezvous state, including
  server/receiver effective and nominal priorities.

* Documentation, requirements mapping, and QEMU semantic coverage were updated
  for objectless Channel and task-backed Rendezvous.

*Bug fixes*

* Rendezvous timeout cleanup now clears receiver TCB wait state instead of
  stale object state.

* Dynamic task dependency checks now include TCB-backed Channel and Rendezvous
  state before allowing task termination.

**0.42.0 (2026-07-27)**

*Changes*

* Corner-case covered: Scheduler coverage now includes dispatch re-evaluation,
  after a running task's effective priority is DEMOTED below a ready task.

* Channel API documentation documentation clearer.

* `kSleepQueueSuspend()` renamed to `kSleepQueueBlockReadyTask()` to make the
  READY-task-only blocking semantics explicit.

* Sleep-queue status `RK_SLEEPING_SUSPENDED` renamed to `RK_SLEEPQ_BLOCKED`;
  the numeric state value is unchanged.

* Trace `top` now prints each task stack's first, last, and `LOWSP` low-water
  addresses, and `kTraceTaskSnapshot()` exposes the same pointers.

* Trace object history now records blocking waits as operation-specific entries
  such as `sendblk`, `recvblk`, `pendblk`, and `lockblk`.

* Rendezvous now copies fixed-size endpoint payload bytes into receiver-owned
  storage before releasing the sender. The message size is configured once in
  `kRendezvousInit()`, keeping Rendezvous distinct from variable-size queues.

*Bug fixes*

* Channel priority adoption and restoration.

* `kChannelDone()` now returns the request descriptor to its memory partition
  before making the waiting caller READY.

* Trace-off builds now consume trace macro arguments in no-op paths, preventing
  `-Werror=unused-variable` failures in priority-change instrumentation.

**0.41.0 (2026-07-23)**

*Changes*

* Port, Channel, and Rendezvous coordination now enforce the single-authority
  rule: tasks that currently own a mutex may use only `RK_NO_WAIT` Port
  send/receive/jam calls; any other Port timeout, Channel call/accept/done, or
  Rendezvous send/receive path is rejected.

* QEMU coverage added for `MSGQ_RQ_19`, `CHAN_RQ_06`, and `RDVZ_RQ_10`
  single-authority mutex/Port/Channel/Rendezvous rejection cases.

* Trace UART RX is interrupt-driven on QEMU targets; the UART ISR buffers input
  and wakes the trace task with a task event.

* Trace `top` now prints each task's run count alongside priority-change and
  CPU tick counters.

* Trace task history now includes effective-priority changes with actor,
  old/new priority, and nominal priority via `hist task/<name-or-pid>`.

* The QEMU microbit logger uses smaller buffers so the trace-enabled demo fits
  in 16 KiB RAM.

* The QEMU makefile now includes generated dependency files, so header changes
  rebuild affected objects.

*Bug fixes*

* `kMesgQueuePostOvw()` now reports the single-slot mailbox precondition before
  applying the Port/mutex ownership restriction.

**0.40.0 (2026-07-21)**

*Changes*

* `RK_EXCHANGE` renamed to `RK_RENDEZVOUS` to make explicit it is unbuffered named send operation.

* Application demo switched to request handoff via rendezvous and trace output
  now includes rendezvous events.

* Trace `top` shows `PCHG`, the number of effective-priority changes recorded
  per task.

* QEMU CI now runs the `krendezvous` unit module on armv7m and armv6m, with
  `RDVZ_RQ_01` through `RDVZ_RQ_09` requirement IDs.

*Bug fixes*

* Sender-side rendezvous timeout invalidates the timed-out message for the
  receiver; a later receive cannot consume the stale payload.

*TODO*
Update Docbook. You can find information of TRACE and RENDEZVOUS services
on `kapi.h`, Wiki and `application.c`.

**0.30.0 (2026-07-19)**

*Changes*

* Feature: RK\_EXCHANGE Synchronous task-to-task exchange objects.

* Feature: TRACE console, object status and history (UART)

*Bug fixes*
Application timer list was nested with timeout list.

**0.20.2 (2026-07-18)**

*Bug fixes*

* potentially undefined `1UL << 32` operation for ready bitmap is no longer executed.

* (in this toolchain/arch it was fine).

* on a chain of mutexes if one happens to not have prio inh enabled
  the PIP doesnt follow through.

**0.20.1 (2026-07-16)**

*Changes*

* `RK_CHANNEL` accept/done now uses an explicit request state transition and a
  single channel-owned active request, with dedicated busy/not-active errors.

* `RK_CHANNEL` finite timeouts can abandon active requests; abandoned request
  envelopes remain channel-owned until the server calls `kChannelDone()`.

**0.19.3 (2026-07-14)**

*Bug fixes*

* `RK_CHANNEL` now cancels timed-out client requests consistently: stale route
  words are removed or skipped, and late server completion frees accepted
  timed-out requests without waking the client.

**0.19.2 (2026-04-26)**

*Bug fixes*

* Scheduler lock nesting fixed.

**0.19.1 (2026-04-20)**

*Changes*

* Improved priority boosting on PORTs mechanism.

* Exposed PORT API.

**0.19.0 (2026-04-18)**

*Changes*

* Removed Task Mail (`kMail*`) API and core module.

**0.18.1 (2026-04-16)**

*Bug fixes*

* Enforced static/dynamic task termination policy: only runtime-spawned dynamic tasks can be terminated; terminating static tasks now returns `RK_ERR_INVALID_OBJ`.

**0.18.0 (2026-04-13)**

*Changes*

* Added support to dynamic tasks.

**0.17.0 (2026-04-04)**

*Changes*

* Cleaned blocking paths.

*Bug fixes*

* `logError`  fails immediately.

**0.16.1 (2026-03-30)**

*Changes*

* `RK_CHANNEL` replies now wake blocked requesters from a channel-owned waiting queue.

* `RK_REQ_BUF` no longer requires an event flag for CHANNEL call/reply flow.

*Bug fixes*

* Logger now marks truncated lines with `?`.

**0.16.0 (2026-03-29)**

*Changes*

* `RK_PORT` is deprecated. Procedure calls happen on `RK_CHANNEL` using a pool of request buffers.

* Semaphore flush is deprecated.

* `RK_MAILBOX` is deprecated.

*Bug fixes*

* Hardened initialisation check.

**0.15.0 (2026-03-22)**

*Changes*

* Timeout-node handling cleanup and hardening.

**0.14.2 (2026-03-19)**

*Changes*

* Port RPC now has an implicit reply route bound to the caller task, so clients no longer need to create and pass an explicit reply mailbox.

```c
/* before */
RK_MAILBOX replyBox;
UINT replyCode = 0U;

kMailboxInit(&replyBox);
kMailboxSetOwner(&replyBox, clientHandle);
kPortSendRecv(&port, (ULONG *)&req, &replyBox, &replyCode, RK_WAIT_FOREVER);

/* now */
UINT replyCode = 0U;

kPortSendRecv(&port, (ULONG *)&req, &replyCode, RK_WAIT_FOREVER);
```

**0.14.1 (2026-03-17)**

*Bug fixes*

* Priority inheritance now requeues a ready mutex owner so its priority change is reflected in the ready queue ordering.

**0.14.0 (2026-03-17)**

*Changes*

* Deferred signals (DSIGNAL) deprecated.

**0.13.2 (2026-03-15)**

*Changes*

* Task mailbox module renamed to `ktaskmail` to avoid confusion with the general `RK_MAILBOX` exchange API; unit-test module/scripts updated accordingly.

**0.13.1 (2026-03-13)**

*Bug fixes*

* kMesgQueueReset defers only from ISR to avoid postproc re-enqueue loops.

* KASR unit harness seeds expected auxiliary tasks to satisfy user-task count.

*Feature changes*

* N/A

*Environment / file tree changes*

* N/A

**0.13.0 (2026-03-11)**

*Bug fixes*

* N/A

*Feature changes*

* Port message structs renamed so numeric suffix reflects payload words (0/2/4).

* Added Task Mailbox

*Environment / file tree changes*

* N/A

**0.12.2 (2026-02-26)**

*Bug fixes*

* N/A

*Feature changes*

* Refactored message queues for two explicit waiting lists (senders/receivers).

*Environment / file tree changes*

* N/A

**0.12.1 (2026-02-26)**

*Bug fixes*

* Number of system tasks depends on `RK_CONF_DSIGNAL` config switch.

*Feature changes*

* N/A

*Environment / file tree changes*

* N/A

**0.12.0 (2026-02-25)**

*Bug fixes*

* N/A

*Feature changes*

* Major refactor of ASR Signals now called Deferred Signals (FIFO delivery, fixed 32 IDs, bounded per-task queue).

*Environment / file tree changes*

* N/A

**0.11.0 (2026-02-23)**

*Bug fixes*

* N/A

*Feature changes*

* Reverted ASRs to a SIGNAL = { sigID, sigInfo, sigHander} record
  enqueued and handled asynchronously (priority or FIFO).

*Environment / file tree changes*

* N/A

**0.10.1 (2026-02-22)**

*Bug fixes*

* N/A

*Feature changes*

* Allowed asynchronous signals to not be queue/siginfo base but also a simple
  32-bit register that is ordered by priority.

*Environment / file tree changes*

* N/A

**0.10.0 (2026-02-22)**

*Bug fixes*

* Scheduler yield  defers the context switch while the scheduler is locked
  (`RK_gPendingCtxtSwtch`), avoiding a PendSV request inside CRs.

*Feature changes*

* Added asynchronous task signals (ASR) (`kSignalAsynch*`).

*Environment / file tree changes*

* GitHub Actions CI

**0.9.19 (2026-02-18)**

*Bug fixes*

* `kPortSendRecv` now marks timed-out client waits as stale reply-mailbox state,
  and clears stale mailbox content at the start of the next call.

* `kPortReply` now uses a non-blocking mailbox post (`RK_NO_WAIT`) so a late
  server reply fails fast (`RK_ERR_MESGQ_FULL`) instead of blocking indefinitely
  when the client has already timed out.

*Environment / file tree changes*

* N/A

**0.9.18 (2026-02-16)**

*Bug fixes*

* `kMesgQueueReset` now defers to PostProc when called from ISR and there are
  waiting tasks, returning immediately instead of waking tasks inline in ISR
  context.

*Feature changes*

* Message queue reset post-processing path was aligned with system post-proc jobs
  (`RK_POSTPROC_JOB_MESGQ_RESET`) for ISR-safe deferred wake handling.

*Environment / file tree changes*

* ARM core headers/sources were consolidated and renamed:

  * `kdefs.h` and `khal.h` -> `kcoredefs.h`

  * `khal.c` -> `kcore.c` (ARMv6-M and ARMv7-M trees)

* `cmsis_gcc.h` is no longer needed.

**0.9.17 (2026-02-15)**

*Bug fixes*

* N/A

*Feature changes*

* PORTS logic moved out of `kmesgq.c` into `kport.c` for maintainability.

*Environment / file tree changes*

* N/A

**0.9.16 (2026-02-14)**

*Bug fixes*

* N/A

*Feature changes*

* PORTS reverted. No per-task mailbox.

*Environment / file tree changes*

* N/A

**0.9.15 (2026-02-12)**

*Bug fixes*

* Blocking calls would accept values above `RK_MAX_PERIOD` silently.

* Flushes and wakes could potentially grab a NULL pointer as `chosenTCBPtr`.

*Feature changes*

* If PORTS are enabled, each TCB has a dedicated pointer to a mailbox.
  Then, the `kPortSendRecv` API is reduced to one parameter (`replyBoxPtr`).
  Each client now must register a mailbox address using `kRegisterMailbox`.
  Optionally, the old behaviour remains with `kPortSendRecvMbox`.

* Flushes on semaphores called from ISRs now run asynchronously on
  `PostProcSysTask`.

* Same applies to sleep queue wake/flush.

* `kSchLock`/`kSchUnlock` are no longer inline functions.

* `kCondVar` broadcast/signal/wait are no longer inline functions.

* System task naming aligned to `PostProcSysTask`.

* Small optimisations for mailbox and binary semaphores were added.

*Environment / file tree changes*

* Makefile now supports ARMv6-M Cortex-M0/QEMU (BBC micro:bit). n/
