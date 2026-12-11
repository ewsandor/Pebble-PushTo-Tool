#!/usr/bin/env python3
"""Fail the build when a 64 KB platform's free heap at load gets too small.

Free heap at load = RAM limit - (.text + .data + .bss) of the release ELF, which is
what the Pebble SDK's post-link memory report prints as "Free RAM available (heap)".
`--build-log` cross-checks the computed value against that report.

THRESHOLD
---------
MIN_FREE_HEAP_BYTES = STARTUP_ALLOCATION_BYTES + MARGIN_BYTES = 1120 + 2048 = 3168 B.

STARTUP_ALLOCATION_BYTES is what flint's app allocates from the heap at startup
(window, layers, catalog and settings state), measured as the debug build's free heap
at load minus the free heap the debug build logs on the flint emulator
("Pebble PushTo Tool started; free heap: N bytes"): 2,892 - 1,772 = 1,120 B at
7fc0894, and 2,860 - 1,740 = 1,120 B with the SGP4 change. Re-measure it when startup
allocations change. The release app needs that much heap to run, plus MARGIN_BYTES
for transient allocations (AppMessage buffers, window and text layers, timers).

A free heap within WARN_WITHIN_BYTES above the threshold only warns, so the next
feature that eats the margin is visible before it breaks the gate.
"""
import argparse
import os
import re
import subprocess
import sys

STARTUP_ALLOCATION_BYTES = 1120
MARGIN_BYTES = 2048
MIN_FREE_HEAP_BYTES = STARTUP_ALLOCATION_BYTES + MARGIN_BYTES
WARN_WITHIN_BYTES = 1024
RAM_BYTES = {"flint": 64 * 1024, "basalt": 64 * 1024, "chalk": 64 * 1024,
             "diorite": 64 * 1024, "emery": 128 * 1024, "gabbro": 128 * 1024}
SDK_SIZE = os.path.expanduser(
    "~/.local/share/pebble-sdk/SDKs/current/toolchain/arm-none-eabi/bin/arm-none-eabi-size")


def elf_footprint(size_tool, elf):
    """Return (text, data, bss) of an ELF from `arm-none-eabi-size`."""
    output = subprocess.run([size_tool, elf], check=True, capture_output=True,
                            text=True).stdout.splitlines()
    return tuple(int(value) for value in output[1].split()[:3])


def report_free_heap(log_text, platform):
    """The SDK report's "Free RAM available (heap)" for a platform, or None."""
    match = re.search(r"%s APP MEMORY USAGE.*?Free RAM available \(heap\):\s+(\d+) bytes" %
                      platform.upper(), log_text, re.S)
    return int(match.group(1)) if match else None


def evaluate(free_heap, threshold=MIN_FREE_HEAP_BYTES, warn_within=WARN_WITHIN_BYTES):
    """'fail', 'warn' or 'ok'."""
    if free_heap < threshold:
        return "fail"
    return "warn" if free_heap < threshold + warn_within else "ok"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--platform", default="flint", choices=sorted(RAM_BYTES))
    parser.add_argument("--elf", help="release ELF (default build/<platform>/pebble-app.elf)")
    parser.add_argument("--size-tool", default=SDK_SIZE if os.path.exists(SDK_SIZE)
                        else "arm-none-eabi-size")
    parser.add_argument("--build-log", help="`pebble build` output to cross-check against")
    parser.add_argument("--threshold", type=int, default=MIN_FREE_HEAP_BYTES)
    args = parser.parse_args(argv)

    elf = args.elf or "build/%s/pebble-app.elf" % args.platform
    text, data, bss = elf_footprint(args.size_tool, elf)
    free_heap = RAM_BYTES[args.platform] - (text + data + bss)
    print("%s: .text %d + .data %d + .bss %d = %d B; free heap at load %d B "
          "(threshold %d B, %d B above it)" % (args.platform, text, data, bss,
                                               text + data + bss, free_heap, args.threshold,
                                               free_heap - args.threshold))
    if args.build_log:
        with open(args.build_log, encoding="utf-8", errors="replace") as log:
            reported = report_free_heap(log.read(), args.platform)
        if reported is None:
            print("::error::No %s memory report in %s" % (args.platform.upper(), args.build_log))
            return 1
        if reported != free_heap:
            print("::error::Computed free heap %d B differs from the SDK report's %d B" %
                  (free_heap, reported))
            return 1
        print("SDK memory report agrees: %d B" % reported)
    verdict = evaluate(free_heap, args.threshold)
    if verdict == "fail":
        print("::error::%s free heap at load is %d B, below the %d B threshold "
              "(tools/check_heap.py)" % (args.platform, free_heap, args.threshold))
        return 1
    if verdict == "warn":
        print("::warning::%s free heap at load is %d B, within %d B of the %d B threshold" %
              (args.platform, free_heap, WARN_WITHIN_BYTES, args.threshold))
    return 0


if __name__ == "__main__":
    sys.exit(main())
