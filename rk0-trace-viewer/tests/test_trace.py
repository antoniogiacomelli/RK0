"""Format and semantic checks against the actual RK0 wire encoder."""
import csv
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from trace_data import decode_frame, export_csv, load_trace, parse_trace


class TraceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "tests" / "reference_frames.rktr").read_bytes()
        cls.frames = [cls.raw[:58], cls.raw[58:109], cls.raw[109:]]

    def test_fixture_matches_rk0_encoder(self):
        compiler = shutil.which("cc")
        if compiler is None:
            self.skipTest("C compiler unavailable; the saved encoder fixture is still tested")
        with tempfile.TemporaryDirectory() as directory:
            exe = Path(directory) / "encoder"
            subprocess.run([compiler, "-std=c99", "-Wno-pointer-to-int-cast",
                            str(ROOT / "tests" / "reference_encoder.c"), "-o", str(exe)], check=True,
                           capture_output=True)
            emitted = subprocess.run([str(exe)], check=True, capture_output=True).stdout
            self.assertEqual(emitted, self.raw)

    def test_object_wire_fields_and_signed_result(self):
        event = decode_frame(self.frames[0])
        self.assertEqual((event.tick, event.actor_seq, event.actor), (100, 5, "Server"))
        self.assertEqual((event.subject, event.operation, event.result, event.value),
                         ("mutex/drive", "LOCK", -7, 3))
        self.assertEqual((event.address, event.actor_pid, event.frame_seq), (0x20001234, 2, 40))

    def test_exchange_object_and_operations(self):
        frame = bytearray(self.frames[0])
        frame[20:28] = b"mailbox\0"
        struct.pack_into("<I", frame, 28, 0xD01FFF05)
        for code, name in ((35, "PEEK"), (36, "OVERWRITE"),
                           (37, "POSTBLK"), (38, "PEEKBLK")):
            with self.subTest(operation=name):
                frame[46] = code
                struct.pack_into("<H", frame, 56, sum(frame[:56]) & 0xFFFF)
                event = decode_frame(frame)
                self.assertEqual((event.subject, event.operation), ("exchg/mailbox", name))

    def test_priority_target_differs_from_actor(self):
        event = decode_frame(self.frames[1])
        self.assertEqual(event.actor, "Client")
        self.assertEqual(event.subject, "task/Server")
        self.assertEqual((event.old, event.new, event.nominal), (12, 3, 12))
        self.assertEqual(event.extra["target_tid"], 2)

    def test_single_slot_mailbox_object(self):
        frame = bytearray(self.frames[0])
        frame[20:28] = b"mailbox\0"
        struct.pack_into("<I", frame, 28, 0xD01FFF09)
        frame[46] = 36  # OVERWRITE
        struct.pack_into("<H", frame, 56, sum(frame[:56]) & 0xFFFF)
        event = decode_frame(frame)
        self.assertEqual((event.subject, event.operation), ("mbox/mailbox", "OVERWRITE"))

    def test_overrun_wire_fields(self):
        event = decode_frame(self.frames[2])
        self.assertEqual(event.kind, "overrun")
        self.assertEqual(event.extra, {"overrun_kind": 1, "period": 10, "late_by": 3, "skipped": 2, "total": 7})

    def test_capture_gaps_and_drops_are_exposed(self):
        trace = parse_trace(self.raw)
        self.assertEqual(len(trace.events), 3)
        self.assertTrue(any("2 dropped records" in note for note in trace.diagnostics))
        self.assertTrue(any("1 missing frames" in note for note in trace.diagnostics))

    def test_bad_frame_does_not_hide_following_valid_frame(self):
        damaged = bytearray(self.frames[0])
        damaged[40] ^= 0x40
        trace = parse_trace(f"KTRACE_FRAME {damaged.hex()}\nKTRACE_FRAME {self.frames[1].hex()}\n")
        self.assertEqual(len(trace.events), 1)
        self.assertEqual(trace.events[0].subject, "task/Server")
        self.assertTrue(any("checksum mismatch" in note for note in trace.diagnostics))

    def test_length_version_hex_and_truncation_are_checked(self):
        for offset, value in ((4, 9), (6, 57)):
            damaged = bytearray(self.frames[0])
            damaged[offset] = value
            with self.assertRaises(ValueError):
                decode_frame(damaged)
        trace = parse_trace("KTRACE_FRAME xyz\n")
        self.assertFalse(trace.events)
        self.assertTrue(trace.diagnostics)
        trace = parse_trace(self.raw[:-2])
        self.assertEqual(len(trace.events), 2)
        self.assertTrue(any("truncated" in note for note in trace.diagnostics))

    def test_console_histories_snapshots_and_event_ordinals(self):
        trace = load_trace(ROOT / "examples" / "demo_trace.log")
        self.assertTrue(trace.demo)
        self.assertEqual(len(trace.events), 39)
        self.assertEqual(sum(event.kind == "priority" for event in trace.events), 12)
        self.assertEqual([len(snapshot.rows) for snapshot in trace.snapshots], [4, 1, 2])
        self.assertFalse(trace.diagnostics)
        server = sorted((e for e in trace.events if e.actor == "Server"), key=lambda e: (e.tick, e.actor_seq))
        self.assertEqual([e.actor_seq for e in server], list(range(30)))
        # The time of an event is its tick, irrespective of another actor's event counter.
        trace = parse_trace("history mutex/lock\nTICK CYCLE TASK OP RET VAL\n100 900 TaskA lock 0 0\n100 1 TaskB lockblk 1 2\n")
        self.assertEqual([e.tick for e in trace.events], [100, 100])
        self.assertEqual([e.actor_seq for e in trace.events], [900, 1])

    def test_ansi_console_and_nonzero_return(self):
        trace = parse_trace("\x1b[32mhistory mutex/drive\x1b[0m\r\nTICK CYCLE TASK OP RET VAL\r\n5 8 Client lockblk -2 7\r\n")
        self.assertEqual(len(trace.events), 1)
        self.assertEqual((trace.events[0].operation, trace.events[0].result), ("LOCKBLK", -2))

    def test_timer_queue_snapshot_preserves_next_tick(self):
        trace = parse_trace("IDX NAME DELTA ACCUM PHASE PERIOD NEXT (TICKS)\n"
                            "0 audit 29872 29872 0 30000 30000\n")
        snapshot, = trace.snapshots
        self.assertEqual(snapshot.title, "Timer queue")
        self.assertEqual(snapshot.headers[-1], "NEXT (TICKS)")
        self.assertEqual(snapshot.rows, [["0", "audit", "29872", "29872", "0", "30000", "30000"]])
        self.assertFalse(trace.diagnostics)

    def test_raw_ticks_and_repeated_captures_are_preserved(self):
        trace = parse_trace("history mem/pool\n4294967294 5 Server free 0 1\n1 6 Server alloc 0 0\n")
        self.assertEqual([e.tick for e in trace.events], [4294967294, 1])
        self.assertTrue(any("not automatically unwrapped" in note for note in trace.diagnostics))
        trace = parse_trace(f"KTRACE_FRAME {self.frames[0].hex()}\nKTRACE_FRAME {self.frames[0].hex()}\n")
        self.assertEqual(len(trace.events), 2)
        self.assertTrue(any("repeated or restarted" in note for note in trace.diagnostics))

    def test_csv_keeps_target_actor_and_original_tick(self):
        trace = parse_trace(self.raw)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "events.csv"
            export_csv(path, trace.events)
            with path.open(newline="", encoding="utf-8") as stream:
                rows = list(csv.DictReader(stream))
            self.assertEqual(len(rows), 3)
            self.assertEqual((rows[1]["actor"], rows[1]["subject"], rows[1]["tick"]),
                             ("Client", "task/Server", "101"))
            self.assertEqual(rows[0]["result"], "-7")


if __name__ == "__main__":
    unittest.main()
