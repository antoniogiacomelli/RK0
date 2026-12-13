#!/usr/bin/env python3
"""Read the trace console from QEMU after a demo reports PASS."""

import argparse
from pathlib import Path
import selectors
import subprocess
import time


def capture(command, pass_marker, output, timeout, snapshots=()):
    deadline = time.monotonic() + timeout
    received = bytearray()
    prompt = b"ktrace> "
    with (
        output.open("wb") as log,
        subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT) as process,
        selectors.DefaultSelector() as selector,
    ):
        selector.register(process.stdout, selectors.EVENT_READ)

        def read_through(marker, stage):
            while True:
                index = received.find(marker)
                if index >= 0:
                    del received[:index + len(marker)]
                    return
                remaining = deadline - time.monotonic()
                if remaining <= 0 or not selector.select(remaining):
                    break
                chunk = process.stdout.read1(4096)
                if not chunk:
                    break
                log.write(chunk)
                received.extend(chunk)
            raise RuntimeError(f"Did not receive {stage}. See {output}.")

        def send(line):
            # Let the emulated micro:bit UART service each byte.
            for byte in line.encode("ascii") + b"\r":
                process.stdin.write(bytes([byte]))
                process.stdin.flush()
                time.sleep(0.02)

        try:
            read_through(pass_marker, "the PASS marker")
            send("capture")
            read_through(b"KTRACE_CAPTURE_BEGIN\r\n", "the capture start")
            read_through(b"KTRACE_CAPTURE_END\r\n", "the complete capture")
            if snapshots:
                read_through(prompt, "the trace prompt after capture")
            for snapshot in snapshots:
                send(snapshot)
                read_through(prompt, f"the complete {snapshot} snapshot")
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    process.kill()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--snapshot", action="append", default=[], help="run a list command after capture")
    parser.add_argument("timeout", type=float)
    parser.add_argument("pass_marker")
    parser.add_argument("output", type=Path)
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    try:
        capture(args.command, args.pass_marker.encode(), args.output, args.timeout, args.snapshot)
    except (OSError, RuntimeError) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"Capture {args.output}")


if __name__ == "__main__":
    main()
