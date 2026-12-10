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
# The firmware can reset with "Event Queue Full" when an install lands within
# about 20-30 s of a boot, so installs wait until it has been up this long.
MIN_UPTIME = 60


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


def settle_after_boot(capture, booted_at, boots, platform, label):
    """Wait until the firmware has been up MIN_UPTIME s; a reboot restarts the wait.

    Returns the updated (booted_at, boots).
    """
    remaining = MIN_UPTIME - (time.monotonic() - booted_at)
    if remaining > 0:
        print(f"{label}: waiting {remaining:.0f} s until the firmware has been up "
              f"{MIN_UPTIME} s", flush=True)
    while time.monotonic() - booted_at < MIN_UPTIME:
        time.sleep(1)
        current = capture.boots() if capture else boots
        if current > boots:
            reasons = capture.reset_reasons() if capture else []
            print(f"{label}: firmware rebooted while settling", flush=True)
            for reason in reasons:
                print(f"    reset reason: {reason}", flush=True)
            wait_until_ready(platform, label)
            booted_at, boots = time.monotonic(), current
    return booted_at, boots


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
    booted_at, boots_seen = time.monotonic(), 0
    records = []
    success = False
    for attempt in range(1, args.attempts + 1):
        started = time.monotonic()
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
                                                   append=console_path.exists())
                    capture.start()
                booted_at = time.monotonic()
                boots_seen = capture.boots()
        boots_before = boots_seen
        if not need_boot:
            booted_at, boots_seen = settle_after_boot(capture, booted_at, boots_seen,
                                                      platform, label)
            boots_before = boots_seen
            started = time.monotonic()
            returncode, output = pebble("install", "--emulator", platform, "--vnc", args.pbw)
        seconds = time.monotonic() - started
        alive = state.qemu_alive(platform)
        boots = capture.boots() if capture else 0
        # An install that "succeeds" while the firmware reboots is not ready.
        ok = returncode == 0 and "App install succeeded" in output and boots == boots_before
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
        # A dead QEMU, a hung command, a failed boot step, or an install that
        # failed without a firmware reboot (after repeated resets the diorite
        # firmware can stay stuck) leaves nothing worth retrying against:
        # restart the emulator.
        rebooted = boots > boots_before
        if alive is False or returncode is None or need_boot or not rebooted:
            why = ("QEMU exited" if alive is False else
                   "command timed out" if returncode is None else
                   "boot step failed" if need_boot else
                   "install failed without a firmware reboot")
            print(f"{label}: {why}; restarting the emulator", flush=True)
            pebble("kill")
            if capture:
                capture.stop()
                capture = None
            need_boot = True
        else:
            print(f"{label}: firmware rebooted; waiting for the watch to answer", flush=True)
            wait_until_ready(platform, label)
            booted_at, boots_seen = time.monotonic(), boots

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
