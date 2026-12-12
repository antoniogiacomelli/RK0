# RK0 Trace Studio

RK0 Trace Studio is the desktop trace viewer included with RK0 0.93.1. It opens
saved captures from QEMU or a board and can retrieve a capture over UART.
Use it to inspect kernel object operations, changes in effective task priority,
periodic overruns and snapshots from the kernel trace console.
[Trace Studio source](https://github.com/antoniogiacomelli/RK0/tree/main/rk0-trace-viewer)

## Install and launch

From the root of your RK0 checkout, run the following with Python 3.10 or newer.

```sh
cd rk0-trace-viewer
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
.venv/bin/python viewer.py
```

On Windows, use `py -3 -m venv .venv` to create the environment and
`.venv\Scripts\python.exe` for the install and launch commands. The requirements
install Qt Widgets through `PySide6-Essentials` and UART support through
`pyserial`.

With no file argument, Studio opens the labelled synthetic demo. Use
**File → Open trace…**, drag a capture into the window, or pass its path to
`viewer.py`. The viewer reads console logs with `hist`, `top`, `list` or
`KTRACE_FRAME` output, as well as binary files containing raw RKTR v1 frames.

## Capture a trace in QEMU

With the RK0 ARM toolchain and QEMU installed, run both commands from the
repository root.

```sh
make PLATFORM=qemu ARCH=armv7m run-trace-demo
rk0-trace-viewer/.venv/bin/python rk0-trace-viewer/viewer.py \
    build/armv7m/qemu-public-benches/trace-demo.log
```

The default `samples` demo streams `KTRACE_FRAME` records for the sample
semaphore, the `drive` mutex, priority inheritance and periodic overruns.
To see the donation and withdrawal on the timeline, filter for `Drive`,
select **Priority changes** and inspect the old, new and nominal priorities.

Pass `TRACE_DEMO` to the same make target to collect a different capture.
The logs are written under `build/<arch>/qemu-public-benches/`.

| `TRACE_DEMO` | Log | Scenario |
| --- | --- | --- |
| `samples` | `trace-demo.log` | Mutex priority inheritance and periodic overruns |
| `transitive-pip` | `trace-pip.log` | Priority inheritance through a chain of mutexes |
| `call-timeout` | `trace-call-timeout.log` | Synchronous call timeout |
| `services` | `trace-services.log` | Kernel service histories and console snapshots |

## Capture a trace from a Nucleo-F103RB

1. With the board connected and the RK0 flashing tools available, build and
   flash the default demo from the repository root.

   ```sh
   make PLATFORM=stm32f103rb run-trace-demo
   ```

2. Let the demo finish. In Studio, choose **File → Capture Trace…** and select
   the board's ST-LINK virtual serial port at **115200 baud**.
3. Click **Capture Trace**. Studio sends `capture` and opens the result when
   the reply finishes. Click **Save Capture…** to keep a `.log` file.

For interactive commands, open **View → KTrace Terminal…**, click **Connect**
and enter `ktrace` for help. Try `top` for task state, `list ksema` for
synchronisation objects, `hist drive` for the mutex history and
`hist task/Drive` for the task's priority history. Console replies appear in
**KTrace**, and application logs appear in **Serial Output**.

For your own firmware, enable `RK_CONF_TRACE`, call `kTraceInit()` at startup
and name the objects to trace with `kTraceNameObject()` after initialising
them. Configure `RK_CONF_TRACE_TASK_PRIO_HISTORY` for priority histories and
a positive `RK_CONF_TRACE_FRAME_BUFFER_DEPTH` to retrieve buffered frames over
UART. Use the platform trace UART hooks for input and output.
[Kernel trace API](https://github.com/antoniogiacomelli/RK0/blob/main/core/inc/kapi.h)

## Inspect and export

- **Timeline** groups events by object or subject. Choose **Actor tracks**
  under **Group by** to group them by the task that performed the operation.
  Click a marker or event row to see its fields in the inspector.
- **Filter** matches all entered words. Combine it with **Event type** to
  restrict the timeline and table to object events, priority changes or overruns.
- **Zoom** with the mouse wheel or `+` and `−`, drag to pan, and use **Fit**
  or `F` to reset the range. Shift-drag to measure an interval in ticks.
- **Snapshots** shows tables captured by `top` and `list`. **Source** shows
  the captured text. **Capture notes** reports issues such as sequence gaps,
  dropped records and checksum failures.
- **File → Export CSV…** exports the filtered events with their raw ticks,
  actors, subjects, result codes and available frame identifiers.

## Reading the timestamps

`TICK` is the raw kernel tick. `CYCLE` is an ordinal that increments for the
actor that made the record. Events at the same tick share a timeline position.
Use the markers to see recorded operations and priority transitions. A
capture covers discrete events and snapshots, so time between markers is
elapsed kernel time and can include execution by several tasks.

RKTR object and priority frames represent records evicted from bounded
histories. The `capture` command reads the buffered frames, then a task
snapshot and the retained histories, without clearing them. When collecting a
frame-only log, also save the relevant `hist` output to include the retained
records. On a running system, each table reflects when it was read. Keep one
session per file, since the viewer displays 32-bit ticks as captured, including
any wrap or restart.
