#!/usr/bin/env python3
"""Build the catalogue's independent STM32F103RB firmware images."""
import argparse
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
SOURCE = Path(__file__).resolve().parent
OUT = ROOT / 'build' / 'interaction_design'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('patterns', nargs='*', help='Example file stems (default: all)')
    parser.add_argument('--jobs', default=8, type=int)
    args = parser.parse_args()
    files = sorted(SOURCE.glob('[0-9]*.c'))
    if args.patterns:
        files = [f for f in files if f.stem in args.patterns]
        if len(files) != len(set(args.patterns)):
            parser.error('Unknown example name')
    logs = OUT / 'build_logs'
    logs.mkdir(parents=True, exist_ok=True)
    success = True
    for source in files:
        command = [
            'make', f'-j{args.jobs}', 'PLATFORM=stm32f103rb', 'BUILD=RELEASE',
            'BUILD_DIR=build/interaction_design/stm32f103rb', f'TARGET={source.stem}',
            f'APP={source.relative_to(ROOT)}',
            'EXTRA_DEFS=-DRK_CONF_TRACE=OFF -DRK_CONF_FAULT=OFF -DRK_CONF_MAILBOX=ON',
        ]
        log = logs / f'{source.stem}.txt'
        with log.open('w') as stream:
            result = subprocess.run(command, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT)
        if result.returncode:
            print(f'{source.stem}: FAILED ({log})', flush=True)
            success = False
        else:
            print(f'{source.stem}: built', flush=True)
    return 0 if success else 1


if __name__ == '__main__':
    sys.exit(main())
