"""Emulator process state and firmware console capture (stdlib only)."""

import json
import os
from pathlib import Path
import re
import socket
import threading
import time

STATE_FILE = Path("/tmp/pb-emulator.json")
BOOT_MARKER = b"Booting firmware"
# The firmware logs why it rebooted, for example "rebooted due to Watchdog: Bits 0x1".
REBOOT_CAUSE = re.compile(rb"rebooted due to ([A-Za-z]+)(?:: LR 0x([0-9a-f]{7}))?")
# An assert logs two hashed records, "NL:<hash> <LR>" and "NL:<hash> <arguments>". The flash
# driver's only argument is its status: -10 or -11 here (hex, 32 bits). Hashes vary by firmware.
STATUS_ASSERT = re.compile(rb"NL:[0-9a-f]+ ([0-9a-f]{7}).{0,64}?NL:[0-9a-f]+ fffffff[56]", re.S)
RESET_MARKERS = ("resetting", "boot bits", "caused a reset", "rebooted", "reset reason")


def qemu_info(platform):
    """Return the qemu entry of the platform's first SDK version, or None."""
    try:
        versions = json.loads(STATE_FILE.read_text())[platform]
        info = next(iter(versions.values()))["qemu"]
    except (OSError, ValueError, KeyError, TypeError, StopIteration, AttributeError):
        return None
    return info if isinstance(info, dict) else None


def qemu_alive(platform):
    """True/False for the QEMU process, None when its pid is unknown."""
    info = qemu_info(platform)
    pid = info.get("pid") if info else None
    if not isinstance(pid, int) or pid <= 0:
        return None
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True


def printable_tail(path, lines=30):
    """Last lines of a file with non-printable bytes removed; "" if missing."""
    try:
        data = Path(path).read_bytes()
    except OSError:
        return ""
    text = "".join(chr(b) for b in data if b in (9, 10) or 32 <= b < 127)
    return "\n".join(text.splitlines()[-lines:])


class ConsoleCapture:
    """Record the QEMU firmware debug console (a single-client TCP server)."""

    def __init__(self, platform, path, connect_timeout=15, append=False):
        self.platform, self.path, self.append = platform, Path(path), append
        self.connect_timeout = connect_timeout
        self.connected = None
        self.offset = 0
        self.sock = None
        self.thread = None
        self.stopping = threading.Event()

    def start(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        if not (self.append and self.path.exists()):
            self.path.write_bytes(b"")
        self.offset = self.path.stat().st_size
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _connect(self):
        deadline = time.monotonic() + self.connect_timeout
        while not self.stopping.is_set():
            info = qemu_info(self.platform)
            port = info.get("serial") if info else None
            if isinstance(port, int):
                try:
                    return socket.create_connection(("127.0.0.1", port), timeout=2)
                except OSError:
                    pass
            if time.monotonic() >= deadline:
                return None
            self.stopping.wait(0.2)
        return None

    def _run(self):
        sock = self._connect()
        if sock is None:
            self.connected = False
            return
        self.sock = sock
        self.connected = True
        sock.settimeout(0.5)
        try:
            with self.path.open("ab") as out:
                while not self.stopping.is_set():
                    try:
                        data = sock.recv(4096)
                    except socket.timeout:
                        continue
                    if not data:
                        break
                    out.write(data)
                    out.flush()
        except OSError:
            pass
        finally:
            try:
                sock.close()
            except OSError:
                pass

    def stop(self):
        self.stopping.set()
        if self.thread is not None:
            self.thread.join(timeout=3)
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass

    def boots(self):
        try:
            return self.path.read_bytes().count(BOOT_MARKER)
        except OSError:
            return 0

    def flash_bug_resets(self):
        """(causes, match): reboot causes since start(), and whether all fit the QEMU flash bug.

        https://github.com/coredevices/qemu/issues/26: the emulated flash fails a status
        check. The firmware asserts and reboots, or deadlocks logging the assert until its
        watchdog reboots it. The watchdog covers firmware tasks only, so an app loop cannot
        trip it, and an app stack overflow reboots with HardFault.
        """
        try:
            data = self.path.read_bytes()[self.offset:]
        except OSError:
            return [], False
        found = REBOOT_CAUSE.findall(data)
        flash_asserts = set(STATUS_ASSERT.findall(data))
        match = all(cause == b"Watchdog" or (cause == b"Assert" and lr in flash_asserts)
                    for cause, lr in found)
        return [cause.decode("ascii") for cause, _ in found], bool(found) and match

    def reset_reasons(self):
        try:
            data = self.path.read_bytes()
        except OSError:
            return []
        reasons = []
        # Plain-text messages sit between binary log records: look at printable runs.
        for run in re.findall(rb"[ -~]{6,}", data):
            line = run.decode("ascii").strip().lstrip("$%&'()*+,-./:;<=>?@[]^_`{|}~ ")
            if any(marker in line.lower() for marker in RESET_MARKERS) and line[:200] not in reasons:
                reasons.append(line[:200])
                if len(reasons) == 5:
                    break
        return reasons
