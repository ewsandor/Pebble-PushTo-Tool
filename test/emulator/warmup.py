#!/usr/bin/env python3
"""Boot an emulator and retry the initial install until the watch is ready.

A freshly booted, CPU-starved emulator can reset during its first install. Only
that initial install is retried; each retry is printed and recorded.
"""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time

import emulator_state as state

ROOT = Path(__file__).resolve().parents[2]
TIMEOUT = 120
READY_MARKER = "WARMUP_WATCH_READY"
READY_SCRIPT = ("pebble.send_and_read(protocol.AppRunState(data=protocol.AppRunStateRequest()), "
                f"protocol.AppRunState, timeout=10); print({READY_MARKER!r})\n")
REBOOT_LIMIT = 90
SETTLE = 5


def pebble(*args, timeout=TIMEOUT, input=None):
    """Run a pebble command; return (returncode, combined output)."""
    try:
        result = subprocess.run(["pebble", *map(str, args)], cwd=ROOT, text=True,
                                input=input, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=timeout)
    except subprocess.TimeoutExpired as error:
        output = error.stdout or ""
        if isinstance(output, bytes):
            output = output.decode(errors="replace")
        return None, output + f"\nTimed out after {timeout} s\n"
    return result.returncode, result.stdout or ""


def wait_until_ready(platform, label):
    """After a firmware reboot, poll until the watch answers, then let it settle."""
    started = time.monotonic()
    while time.monotonic() - started < REBOOT_LIMIT:
        _, output = pebble("repl", "--emulator", platform, "--vnc",
                           input=READY_SCRIPT, timeout=30)
        if READY_MARKER in output.splitlines():
            print(f"{label}: watch answered {time.monotonic() - started:.1f} s after the "
                  f"reboot; settling {SETTLE} s", flush=True)
            time.sleep(SETTLE)
            return True
        time.sleep(2)
    print(f"{label}: watch did not answer within {REBOOT_LIMIT} s; retrying anyway",
          flush=True)
    return False


def tail(text, lines=20):
    return "\n".join(f"    {line}" for line in text.splitlines()[-lines:])


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", required=True)
    parser.add_argument("--pbw", required=True, type=Path)
    parser.add_argument("--location", nargs=2, default=["40", "-105"], metavar=("LAT", "LON"))
    parser.add_argument("--attempts", type=int, default=4)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args(argv)
    args.pbw = args.pbw.resolve()
    if args.attempts < 1:
        parser.error("--attempts must be positive")
    platform, label = args.platform, f"warmup {args.platform}"
    scratch = None
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        console_path = args.report.parent / "warmup-console.log"
    else:
        scratch = tempfile.TemporaryDirectory()
        console_path = Path(scratch.name) / "warmup-console.log"

    capture = None
    need_boot = True
    records = []
    success = False
    for attempt in range(1, args.attempts + 1):
        started = time.monotonic()
        boots_before = capture.boots() if capture else 0
        returncode, output = 0, ""
        if need_boot:
            returncode, output = pebble("emu-set-location", "--emulator", platform,
                                        "--vnc", *args.location)
            if returncode == 0:
                need_boot = False
                if capture is None or capture.connected is False:
                    if capture:
                        capture.stop()
                    capture = state.ConsoleCapture(platform, console_path,
                                                   append=capture is not None)
                    capture.start()
                    boots_before = 0
        if not need_boot:
            returncode, output = pebble("install", "--emulator", platform, "--vnc", args.pbw)
        seconds = time.monotonic() - started
        ok = returncode == 0 and "App install succeeded" in output
        alive = state.qemu_alive(platform)
        boots = capture.boots() if capture else 0
        reasons = capture.reset_reasons() if capture else []
        records.append({"attempt": attempt, "success": ok, "seconds": round(seconds, 1),
                        "returncode": returncode, "qemu_alive": alive,
                        "firmware_boots": boots, "reset_reasons": reasons})
        if ok:
            success = True
            break
        yes = {True: "yes", False: "no", None: "unknown"}[alive]
        print(f"{label}: attempt {attempt}/{args.attempts} failed after {seconds:.1f} s "
              f"(qemu alive: {yes}, firmware boots: {boots})", flush=True)
        print(tail(output), flush=True)
        for reason in reasons:
            print(f"    reset reason: {reason}", flush=True)
        if attempt == args.attempts:
            break
        if alive is False:
            print(f"{label}: QEMU exited; restarting the emulator", flush=True)
            pebble("kill")
            if capture:
                capture.stop()
                capture = None
            need_boot = True
        elif boots > boots_before:
            print(f"{label}: firmware rebooted; waiting for the watch to answer", flush=True)
            wait_until_ready(platform, label)
        else:
            time.sleep(5)

    if capture:
        capture.stop()
    if success:
        retries = len(records) - 1
        print(f"{label}: ready after {len(records)} attempt(s) "
              f"({retries} retr{'y' if retries == 1 else 'ies'})", flush=True)
    else:
        print(f"{label}: FAILED after {len(records)} attempt(s)", flush=True)
    if args.report:
        args.report.write_text(json.dumps({"platform": platform, "success": success,
                                           "attempts": records}, indent=2) + "\n")
    if scratch:
        scratch.cleanup()
    return 0 if success else 1


if __name__ == "__main__":
    sys.exit(main())
