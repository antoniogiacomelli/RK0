# RK0 Trace Studio

A Python/Qt desktop viewer for the trace RK0 already produces. Open a saved
console capture or RKTR v1 binary file, filter records, inspect events, view
priority transitions and console snapshots, and export the visible events to CSV.

See the [Trace Studio guide](../docs/Trace-Viewer.md) for the RK0 0.93.1
workflow, including QEMU captures and Nucleo setup.

## Run on macOS

Requires Python 3.10 or newer. Run these commands inside `rk0-trace-viewer`.

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
.venv/bin/python viewer.py
```

With no input file, the application opens a clearly labelled synthetic demo.
To open your capture directly:

```sh
.venv/bin/python viewer.py /path/to/your-capture.log
```

The same source runs on Linux and Windows with Qt for Python. On Windows,
use `.venv\Scripts\python.exe` for the install and launch commands.

The viewer uses `PySide6-Essentials` for Qt Widgets and `pyserial` for the
serial console. Install the requirements with the same Python you use to run
Studio. Restart Studio after installing them.

## Capture from a board

Run the RK0 trace demo with buffered trace frames enabled. The
`make run-trace-demo PLATFORM=stm32f103rb` target builds and flashes this
configuration. After the run, choose **File → Capture Trace**, select the
probe's serial port at 115200 baud, and click **Capture Trace**. Studio opens
the capture and **Save Capture** writes it as a `.log` file.

Open **View → KTrace Terminal**, choose **Connect**, and press Enter to send
`top`, `list ksema`, `hist drive`, or `hist task/Drive`. Type `ktrace` for help.
The **KTrace** tab shows commands and their replies. Application logs appear
under **Serial Output**. Build and flash the current firmware to route replies
to the KTrace tab. Older firmware replies appear under Serial Output and can
still be captured with **Capture Trace**.

The firmware's `capture` command retrieves the buffered frames, a task snapshot,
and retained histories without clearing them. With a running workload those
tables reflect the time each was read.

## Existing input formats

The reader follows these files at RK0 commit
[`fc0797645e13ef5ed958ee6a66e3d6d52c76a1d2`](https://github.com/antoniogiacomelli/RK0/tree/fc0797645e13ef5ed958ee6a66e3d6d52c76a1d2):

- `core/inc/ktrace.h`: record types and operation enumeration.
- `core/src/ktrace.c`: console formatting, RKTR frame encoding, record counters.
- `core/inc/kcommondefs.h`: object IDs and the 8-byte name field.

Supported inputs:

1. Console object histories printed by `hist` / `history`:

   ```text
   history mutex/drive
   TICK     CYCLE    TASK     OP       RET VAL
        100        5 Server   lock        0 0
   ```

2. Console priority histories:

   ```text
   history task/Server
   TICK     CYCLE    ACTOR    REASON   OLD NEW NOM
        101        2 Client   prio      12   3  12
   ```

3. Hexadecimal `KTRACE_FRAME` lines from stdout or `dump frames`.
   All three current frame kinds are supported: object records, priority
   transitions, and periodic overruns. Length, version, kind, and checksum
   are validated. Invalid frames produce capture notes and do not hide
   subsequent valid records.

4. Concatenated raw RKTR v1 frames, beginning with the `RKTR` magic bytes.

5. Console `top` and `list` tables for tasks, IPC, objects, messaging,
   synchronisation, memory pools, sleep queues, MRM, and timers.

Existing terminal output can also be saved to a file and opened directly.

## Using the viewer

- **Open trace** or drag a local file onto the window.
- **Timeline:** named subject/object tracks, or switch to actor tracks.
- **Zoom:** wheel over the timeline, or use `+` and `−`. Drag to pan; `Fit`
  or `F` restores the full range.
- **Measure:** Shift-drag an interval to see its width in ticks. This is a
  tick interval, not an inferred execution-time measurement.
- **Filter:** search for task, object, or operation; multiple words must all
  match. Combine search with the event-type selector.
- **Inspect:** click a marker or table row. Priority targets and the actors
  that changed them are shown separately.
- **Snapshots:** inspect the console tables independently of event history.
- **Source:** see the original captured text. Very long text previews are
  limited to 2 million characters; parsing still uses the complete file.
- **Export CSV:** saves all filtered rows, including raw ticks, actor ordinals,
  result codes, original line numbers, frame sequences, and extra fields.

## What the trace means

`TICK` is the raw kernel tick, used as the timeline coordinate. `CYCLE` /
`actorCycle` is incremented per actor when a record is made. It is **not a
hardware cycle count** and is never converted to microseconds or used to order
different tasks' events. The viewer keeps records at the same tick aligned;
their vertical arrangement does not assert an order. The event table is stable
within equal ticks and retains input order.

Priority changes appear as `old → new` markers. There is no interpolation of
unobserved priority states. Nonzero result codes are retained exactly, without
classifying expected unsuccessful operations as kernel faults.

The current RKTR persistence path exports records evicted from the bounded
history rings. A frame dump can therefore omit the still-retained tail. Save
the relevant `hist` output as well if you need that tail. Frame sequence gaps,
reported backlog drops, frame-buffer drops, repeated sequences, and checksum
failures are reported as capture notes. The viewer does not add these counts
together as though they were disjoint losses. It retains repeated rows rather
than guessing whether two captures represent the same object lifetime.

Raw 32-bit ticks are not automatically unwrapped. Use one capture session per
file; a large tick range produces a note about possible wrap or restart. The
v1 binary reader uses the current fixed 8-byte names and 32-bit pointer fields.
Unknown wire versions are rejected, not guessed.

These events and snapshots do not constitute a complete task-switch trace.
The viewer shows recorded events and priority transitions, without inventing
running intervals, complete ready/blocked intervals, buffer lifetimes, causal
arrows, or reply-collection events absent from the capture. Such views can be
added when their required records are available.

## Validation and development

The parser has no third-party dependencies. Run its tests with:

```sh
python -m unittest discover -s tests -p test_trace.py -v
```

The reference fixture contains **synthetic input** encoded by seven functions
copied unchanged from RK0's actual C encoder. `tests/reference_encoder.c` includes
their attribution and source commit. If `cc` is installed, a test compiles that
encoder and confirms the fixture byte-for-byte. Other tests check signed results,
different actor/priority-target identities, overruns, losses, corrupt/truncated
frames, console snapshots, event ordinals, wrap retention, and CSV export.

After installing Qt, run the desktop interaction checks:

```sh
python -m unittest discover -s tests -p test_gui.py -v
```

These use Qt's offscreen platform and test filtering, row/marker selection,
inspection, zoom/fit, interval measurement, grouping, binary input, snapshots,
and serial capture and commands on a shared connection. On macOS, Studio
captured 79 frames, 16 retained history records, and one task snapshot over USB
after the Nucleo-F103RB demo finished.
Large-capture performance has not been benchmarked. Parsing is synchronous;
the timeline draws visible tick ranges and coalesces dense markers per pixel
while retaining every row in the event table.

Generate a preview image with:

```sh
python viewer.py --screenshot preview.png
```

`preview.png` in this package shows the included synthetic demo.

## License

Apache-2.0. The reference encoder contains code from RK0, copyright 2026
Antonio Giacomelli. See `LICENSE`.
