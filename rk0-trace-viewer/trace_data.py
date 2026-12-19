"""RK0 trace reader. No GUI dependencies; timestamps remain raw kernel ticks."""
from __future__ import annotations

from dataclasses import asdict, dataclass, field
import csv
import json
from pathlib import Path
import re
import struct

SOURCE_COMMIT = "fc0797645e13ef5ed958ee6a66e3d6d52c76a1d2"
OPS = ("? INIT NAME QUERY ALLOC FREE SEND RECV JAM POST PEND BLOCK WAKE "
       "TIMEOUT RESET LOCK UNLOCK CALL ACCEPT DONE RESERVE PUBLISH GET UNGET "
       "CANCEL RELOAD EXPIRE SENDBLK RECVBLK JAMBLK PENDBLK LOCKBLK "
       "WAIT WAITBLK OVERRUN PEEK OVERWRITE POSTBLK PEEKBLK").split()
OBJECT_TYPES = {
    0xD00FFF01: "sema", 0xD00FFF02: "sleepq", 0xD00FFF03: "barrier",
    0xD00FFF04: "mutex", 0xD01FFF01: "mesgq", 0xD01FFF02: "mrm",
    0xD01FFF04: "mesg", 0xD01FFF05: "exchg",  # Legacy RKTR v1 mailbox captures
    0xD01FFF06: "channel", 0xD01FFF07: "amesg",
    0xD01FFF08: "bcast", 0xD01FFF09: "mbox", 0xD02FFF01: "timer", 0xD04FFF01: "mem",
    0xD08FFF01: "task",
}
SNAPSHOT_TITLES = {
    "PID NAME": "Tasks", "PID TASK": "IPC relationships", "TYPE NAME OWNER BUF": "Messages",
    "TYPE NAME OWNER LOCK": "Synchronisation", "TYPE NAME EVENTS": "Objects",
    "NAME BLKSZ": "Memory pools", "NAME WAIT LOST": "Sleep queues",
    "NAME WORDS": "Most-recent messages", "NAME ACT RLD": "Timers",
    "IDX NAME": "Timer queue",
}
ANSI = re.compile(r"\x1b\[[0-?]*[ -/]*[@-~]")


@dataclass
class Event:
    tick: int
    actor_seq: int
    actor: str
    subject: str
    operation: str
    kind: str = "object"
    result: int | None = None
    value: int | None = None
    old: int | None = None
    new: int | None = None
    nominal: int | None = None
    frame_seq: int | None = None
    actor_pid: int | None = None
    address: int | None = None
    dropped: int = 0
    line: int = 0
    source: str = "history"
    extra: dict = field(default_factory=dict)

    @property
    def track(self) -> str:
        suffix = f" @ {self.address:08x}" if self.address is not None else ""
        return self.subject + suffix

    @property
    def summary(self) -> str:
        if self.kind == "priority":
            return f"{self.old} → {self.new}  (nominal {self.nominal})"
        if self.kind == "overrun":
            return f"late {self.extra['late_by']} ticks · skipped {self.extra['skipped']}"
        return "—" if self.value is None else str(self.value)


@dataclass
class Snapshot:
    title: str
    headers: list[str]
    rows: list[list[str]] = field(default_factory=list)
    line: int = 0


@dataclass
class Trace:
    events: list[Event] = field(default_factory=list)
    snapshots: list[Snapshot] = field(default_factory=list)
    diagnostics: list[str] = field(default_factory=list)
    raw: str = ""
    name: str = ""
    demo: bool = False


def _name(raw: bytes) -> str:
    return raw.split(b"\0", 1)[0].decode("utf-8", "replace") or "?"


def decode_frame(data: bytes, line: int = 0) -> Event:
    """Decode the fixed 8-byte-name RKTR v1 format emitted by ktrace.c."""
    if len(data) < 8 or data[:4] != b"RKTR":
        raise ValueError("not an RKTR frame")
    version, kind, length = struct.unpack_from("<BBH", data, 4)
    if version != 1:
        raise ValueError(f"unsupported RKTR version {version}")
    expected = {1: 58, 2: 51, 3: 64}.get(kind)
    if expected is None:
        raise ValueError(f"unknown RKTR record kind {kind}")
    if length != len(data) or length != expected:
        raise ValueError(f"invalid frame length {length}; expected {expected}, got {len(data)}")
    stored = struct.unpack_from("<H", data, len(data) - 2)[0]
    if sum(data[:-2]) & 0xFFFF != stored:
        raise ValueError("frame checksum mismatch")
    sequence, dropped, address = struct.unpack_from("<III", data, 8)
    subject = _name(data[20:28])
    common = dict(frame_seq=sequence, dropped=dropped, address=address,
                  line=line, source="RKTR v1")
    if kind == 1:
        oid, tick, seq, value, ret, op, pid, actor = struct.unpack_from("<IIIIhBB8s", data, 28)
        return Event(tick, seq, _name(actor), f"{OBJECT_TYPES.get(oid, f'0x{oid:08x}')}/{subject}",
                     OPS[op] if op < len(OPS) else f"OP_{op}", result=ret, value=value,
                     actor_pid=pid, extra={"object_id": f"0x{oid:08x}"}, **common)
    if kind == 2:
        tick, seq, tid, pid, old, new, nominal, actor = struct.unpack_from("<IIBBBBB8s", data, 28)
        return Event(tick, seq, _name(actor), f"task/{subject}", "PRIORITY", "priority",
                     old=old, new=new, nominal=nominal, actor_pid=pid,
                     extra={"target_tid": tid}, **common)
    tick, seq, pid, overrun_kind, actor, period, late, skipped, total = struct.unpack_from(
        "<IIBB8sIIII", data, 28)
    return Event(tick, seq, _name(actor), f"task/{subject}", "OVERRUN", "overrun",
                 actor_pid=pid, extra={"overrun_kind": overrun_kind, "period": period,
                                      "late_by": late, "skipped": skipped, "total": total}, **common)


def _binary(data: bytes, trace: Trace) -> None:
    offset, frame_number = 0, 0
    while offset < len(data):
        start = data.find(b"RKTR", offset)
        if start < 0:
            trace.diagnostics.append(f"Binary: {len(data) - offset} trailing bytes ignored.")
            break
        if start != offset:
            trace.diagnostics.append(f"Binary: skipped {start - offset} bytes at offset {offset}.")
        if len(data) - start < 8:
            trace.diagnostics.append(f"Binary: truncated frame header at offset {start}.")
            break
        length = struct.unpack_from("<H", data, start + 6)[0]
        try:
            if length < 8 or length > 64:
                raise ValueError(f"invalid frame size {length}")
            if start + length > len(data):
                raise ValueError("truncated frame")
            frame_number += 1
            trace.events.append(decode_frame(data[start:start + length], frame_number))
            offset = start + length
        except ValueError as exc:
            trace.diagnostics.append(f"Binary offset {start}: {exc}.")
            offset = start + 1


def parse_trace(data: bytes | str, name: str = "") -> Trace:
    trace = Trace(name=name)
    if isinstance(data, bytes) and data.startswith(b"RKTR"):
        trace.raw = "Binary RKTR capture\n\n" + data[:32768].hex(" ")
        _binary(data, trace)
    else:
        text = data.decode("utf-8", "replace") if isinstance(data, bytes) else data
        trace.raw = text
        trace.demo = "RK0_VIEWER_DEMO" in text
        section: str | None = None
        snapshot: Snapshot | None = None
        for number, raw in enumerate(text.splitlines(), 1):
            line = ANSI.sub("", raw).strip().lstrip("\ufeff")
            if "KTRACE_FRAME" in line:
                try:
                    payload = line.split("KTRACE_FRAME", 1)[1].strip()
                    trace.events.append(decode_frame(bytes.fromhex(payload), number))
                except ValueError as exc:
                    trace.diagnostics.append(f"Line {number}: {exc}.")
                continue
            dump = re.search(r"KTRACE_DUMP\s+frames=(\d+)\s+dropped=(\d+)", line)
            if dump and int(dump[2]):
                trace.diagnostics.append(f"Line {number}: frame buffer reports {dump[2]} dropped frames.")
            if line == "ktrace: frame buffer disabled":
                trace.diagnostics.append(f"Line {number}: the target has no buffered frames. Capture includes retained records.")
                continue
            history = re.fullmatch(r"history\s+(\S+)", line)
            if history:
                section, snapshot = history[1], None
                continue
            collapsed = " ".join(line.split())
            title = next((v for k, v in SNAPSHOT_TITLES.items() if collapsed.startswith(k)), None)
            if title:
                section = None
                headers = line.split()
                if title == "Timer queue" and headers[-2:] == ["NEXT", "(TICKS)"]:
                    headers[-2:] = ["NEXT (TICKS)"]
                snapshot = Snapshot(title, headers, line=number)
                trace.snapshots.append(snapshot)
                continue
            if line.startswith("ktrace>"):
                section, snapshot = None, None
                continue
            if not line or line.startswith(("TICK ", "#", "KTRACE_DUMP")):
                continue
            if section and re.match(r"^\d+\s+\d+\s", line):
                values = line.split()
                try:
                    tick, seq = int(values[0]), int(values[1])
                    if section.startswith("task/"):
                        if len(values) != 7 or values[3].lower() != "prio":
                            raise ValueError("invalid task priority history row")
                        trace.events.append(Event(tick, seq, values[2], section, "PRIORITY", "priority",
                                                  old=int(values[4]), new=int(values[5]), nominal=int(values[6]),
                                                  line=number))
                    else:
                        if len(values) != 6:
                            raise ValueError("invalid object history row")
                        trace.events.append(Event(tick, seq, values[2], section, values[3].upper(),
                                                  result=int(values[4]), value=int(values[5]), line=number))
                except (ValueError, IndexError) as exc:
                    trace.diagnostics.append(f"Line {number}: {exc}.")
            elif snapshot and not line.startswith(("(", "ktrace:", "KTRACE_")):
                row = line.split()
                if len(row) == len(snapshot.headers):
                    snapshot.rows.append(row)
                else:
                    # Other UART/application output need not be a snapshot row.
                    trace.diagnostics.append(f"Line {number}: not a {snapshot.title.lower()} row; preserved in Source.")
    previous_frame: int | None = None
    for event in trace.events:
        if event.dropped:
            trace.diagnostics.append(f"Frame {event.frame_seq}: overflow backlog reports {event.dropped} dropped records.")
        if event.frame_seq is not None:
            if previous_frame is not None:
                delta = (event.frame_seq - previous_frame) & 0xFFFFFFFF
                if 1 < delta < 0x80000000:
                    trace.diagnostics.append(f"Frame sequence {previous_frame} → {event.frame_seq}: {delta - 1} missing frames in capture.")
                elif delta == 0 or delta >= 0x80000000:
                    trace.diagnostics.append(f"Frame sequence repeated or restarted at {event.frame_seq}; records retained.")
            previous_frame = event.frame_seq
    ticks = [e.tick for e in trace.events]
    if ticks and max(ticks) - min(ticks) > 0x7FFFFFFF:
        trace.diagnostics.append("Raw ticks span more than half the 32-bit range. A wrap or capture restart may be present; ticks are not automatically unwrapped.")
    if not trace.events and not trace.snapshots:
        trace.diagnostics.append("No recognised trace rows. Open console history output, a KTRACE_FRAME log, or a raw RKTR v1 file.")
    return trace


def load_trace(path: str | Path) -> Trace:
    path = Path(path)
    return parse_trace(path.read_bytes(), path.name)


def export_csv(path: str | Path, events: list[Event]) -> None:
    headers = list(Event.__dataclass_fields__)
    with Path(path).open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=headers)
        writer.writeheader()
        for event in events:
            row = asdict(event)
            row["extra"] = json.dumps(row["extra"], ensure_ascii=False)
            writer.writerow(row)
