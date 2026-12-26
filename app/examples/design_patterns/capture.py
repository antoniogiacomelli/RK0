#!/usr/bin/env python3
"""Flash and capture each STM32F103RB example via J-Link and the VCP."""
import argparse
import os
from pathlib import Path
import select
import subprocess
import sys
import termios
import time


def jlink(commands, log):
    result = subprocess.run(
        ['JLinkExe', '-device', 'STM32F103RB', '-if', 'SWD', '-speed', '4000',
         '-autoconnect', '1', '-NoGui', '1', '-ExitOnError', '1'],
        input=commands, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        timeout=45,
    )
    log.write_text(result.stdout)
    if result.returncode or ('verifybin ' in commands and 'Verify successful.' not in result.stdout):
        raise RuntimeError(f'J-Link failed; see {log}')


def open_serial(port):
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    attrs[0] = attrs[1] = attrs[3] = 0
    attrs[2] = termios.CS8 | termios.CLOCAL | termios.CREAD
    attrs[4] = attrs[5] = termios.B115200
    attrs[6][termios.VMIN] = attrs[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def capture(image, fd, output, timeout):
    name = image.stem
    termios.tcflush(fd, termios.TCIFLUSH)
    jlink(f'r\nh\nloadbin {image.resolve()} 0x08000000\nverifybin {image.resolve()} 0x08000000\nr\ng\nq\n',
          output / f'{name}.jlink.txt')
    deadline = time.monotonic() + timeout
    data = b''
    header = f'RK0 interaction design | {name} | 100 Hz\r\n'.encode()
    started = False
    with (output / f'{name}.uart.txt').open('wb') as log:
        while time.monotonic() < deadline:
            if not select.select([fd], [], [], 0.1)[0]:
                continue
            chunk = os.read(fd, 4096)
            data += chunk
            if not started:
                pos = data.find(header)
                if pos < 0:
                    data = data[-len(header):]
                    continue
                data = data[pos:]
                started = True
                chunk = data
            log.write(chunk)
            log.flush()
            if data.endswith(b'PASS\r\n') or (b'FAIL:' in data and data.endswith(b'\r\n')):
                break
    passed = started and data.endswith(b'PASS\r\n') and b'FAIL:' not in data
    print(f'{name}: {"PASS" if passed else "FAIL or timeout"} ({len(data)} UART bytes)', flush=True)
    return passed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--timeout', default=16, type=float)
    parser.add_argument('--backup', type=Path, help='Save current flash before the first example')
    parser.add_argument('--restore', type=Path, help='Restore this previously saved flash image after capture')
    parser.add_argument('images', nargs='+', type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    if args.backup:
        args.backup.parent.mkdir(parents=True, exist_ok=True)
        jlink(f'h\nsavebin {args.backup.resolve()} 0x08000000 0x20000\ng\nq\n', args.output / 'backup.jlink.txt')
        if args.backup.stat().st_size != 0x20000:
            raise RuntimeError('Flash backup did not contain 128 KiB')
    fd = open_serial(args.port)
    results = []
    try:
        for image in args.images:
            results.append(capture(image, fd, args.output, args.timeout))
    finally:
        os.close(fd)
        if args.restore:
            jlink(f'r\nh\nloadbin {args.restore.resolve()} 0x08000000\nverifybin {args.restore.resolve()} 0x08000000\nr\ng\nq\n', args.output / 'restore.jlink.txt')
    return 0 if all(results) else 1


if __name__ == '__main__':
    sys.exit(main())
