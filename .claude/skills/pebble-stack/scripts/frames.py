#!/usr/bin/env python3
"""Largest per-function stack frames in a linked app ELF (works after LTO).

Usage: frames.py build/<platform>/pebble-app.elf [N] [REGEX]

Reads prologue push/sub sp instructions with the SDK's objdump. Does not see
dynamic allocas or frames grown later in a function; use it to compare builds.
"""
import os, re, subprocess, sys

OBJDUMP = os.path.expanduser(
    '~/.local/share/pebble-sdk/SDKs/current/toolchain/arm-none-eabi/bin/arm-none-eabi-objdump')

def main():
    elf = sys.argv[1]
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 25
    pattern = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None
    out = subprocess.run([OBJDUMP, '-d', '--no-show-raw-insn', elf],
                         capture_output=True, text=True, check=True).stdout
    frames, fn, seen = {}, None, 0
    for line in out.splitlines():
        m = re.match(r'^[0-9a-f]+ <(.+)>:$', line)
        if m:
            fn, seen = m.group(1), 0
            frames[fn] = 0
            continue
        if fn is None or seen > 8:
            continue
        seen += 1
        m = (re.search(r'\bpush(?:\.w)?\s+\{([^}]*)\}', line) or
             re.search(r'stmdb\s+sp!,\s*\{([^}]*)\}', line))
        if m:
            frames[fn] += 4 * len([r for r in m.group(1).split(',') if r.strip()])
            continue
        m = re.search(r'\bsub(?:\.w|w)?\s+sp,\s*(?:sp,\s*)?#(\d+)', line)
        if m:
            frames[fn] += int(m.group(1))
    rows = sorted(frames.items(), key=lambda item: -item[1])
    if pattern:
        rows = [row for row in rows if pattern.search(row[0])]
    for name, size in rows[:count]:
        print('%5d %s' % (size, name))

if __name__ == '__main__':
    main()
