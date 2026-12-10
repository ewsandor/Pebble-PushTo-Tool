import contextlib
import io
import json
from pathlib import Path
import socket
import tempfile
import unittest
from unittest.mock import patch

import emulator_state
import warmup


class FakeCapture:
    instances = []

    def __init__(self, platform, path, append=False):
        self.connected = True
        self.boot_count = 0
        self.reasons = []
        FakeCapture.instances.append(self)

    def start(self):
        pass

    def stop(self):
        pass

    def boots(self):
        return self.boot_count

    def reset_reasons(self):
        return self.reasons


class WarmupTests(unittest.TestCase):
    def run_warmup(self, results, alive=True, extra=(), boots=None):
        """results: (returncode, output[, firmware boots after the call]) per pebble call."""
        calls = []
        queue = list(results)

        def fake_pebble(*args, **kwargs):
            calls.append(args)
            result = queue.pop(0) if queue else (0, "App install succeeded\n")
            if len(result) == 3:
                FakeCapture.instances[-1].boot_count = result[2]
            return result[:2]

        FakeCapture.instances = []
        out = io.StringIO()
        with tempfile.TemporaryDirectory() as directory:
            report = Path(directory) / "out/warmup.json"
            with patch.object(warmup, "pebble", side_effect=fake_pebble), \
                 patch.object(warmup.state, "ConsoleCapture", FakeCapture), \
                 patch.object(warmup.state, "qemu_alive",
                              side_effect=alive if isinstance(alive, list) else lambda p: alive), \
                 patch.object(warmup, "MIN_UPTIME", 0), \
                 patch.object(warmup.time, "sleep") as sleep, \
                 contextlib.redirect_stdout(out):
                code = warmup.main(["--platform", "diorite", "--pbw", "x.pbw",
                                    "--report", str(report), *extra])
            return code, calls, out.getvalue(), json.loads(report.read_text()), sleep

    def test_success_on_first_attempt(self):
        code, calls, output, report, _ = self.run_warmup(
            [(0, ""), (0, "App install succeeded\n")])
        self.assertEqual(code, 0)
        self.assertEqual([c[0] for c in calls], ["emu-set-location", "install"])
        self.assertIn("ready after 1 attempt(s) (0 retries)", output)
        self.assertTrue(report["success"])
        self.assertEqual(len(report["attempts"]), 1)

    def test_retry_is_reported_and_recorded(self):
        code, calls, output, report, _ = self.run_warmup(
            [(0, ""), (1, "boom\n"), (0, ""), (0, ""), (0, "App install succeeded\n")])
        self.assertEqual(code, 0)
        # An install that fails without a firmware reboot restarts the emulator.
        self.assertEqual([c[0] for c in calls],
                         ["emu-set-location", "install", "kill", "emu-set-location", "install"])
        self.assertIn("attempt 1/4 failed", output)
        self.assertIn("install failed without a firmware reboot; restarting the emulator", output)
        self.assertIn("ready after 2 attempt(s) (1 retry)", output)
        self.assertEqual([a["success"] for a in report["attempts"]], [False, True])
        self.assertEqual(report["attempts"][0]["returncode"], 1)

    def test_firmware_boot_during_failed_attempt_waits_for_reboot(self):
        _, calls, output, _, sleep = self.run_warmup(
            [(0, ""), (1, "x\n", 1), (1, "Connection refused\n"),
             (0, ">>> AppRunState(...)\nWARMUP_WATCH_READY\n"),
             (0, "App install succeeded\n")])
        self.assertEqual([c[0] for c in calls],
                         ["emu-set-location", "install", "repl", "repl", "install"])
        self.assertEqual([c.args for c in sleep.call_args_list], [(2,), (warmup.SETTLE,)])
        self.assertIn("firmware rebooted", output)
        self.assertIn("watch answered", output)

    def test_install_that_succeeds_during_a_reboot_is_retried(self):
        code, calls, output, report, _ = self.run_warmup(
            [(0, ""), (0, "App install succeeded\n", 1),
             (0, "WARMUP_WATCH_READY\n"), (0, "App install succeeded\n")])
        self.assertEqual(code, 0)
        self.assertEqual([c[0] for c in calls],
                         ["emu-set-location", "install", "repl", "install"])
        self.assertEqual([a["success"] for a in report["attempts"]], [False, True])

    def test_settle_waits_for_uptime_and_restarts_after_a_reboot(self):
        clock = {"now": 0.0}
        capture = FakeCapture("diorite", None)

        def fake_sleep(seconds):
            clock["now"] += seconds
            if clock["now"] >= 10:
                capture.boot_count = 1

        with patch.object(warmup.time, "monotonic", lambda: clock["now"]), \
             patch.object(warmup.time, "sleep", side_effect=fake_sleep), \
             patch.object(warmup, "wait_until_ready") as ready, \
             contextlib.redirect_stdout(io.StringIO()) as out:
            booted_at, boots = warmup.settle_after_boot(capture, 0.0, 0, "diorite", "w")
        ready.assert_called_once()
        self.assertEqual((booted_at, boots), (10.0, 1))
        self.assertGreaterEqual(clock["now"], 10 + warmup.MIN_UPTIME)
        self.assertIn("firmware rebooted while settling", out.getvalue())

    def test_all_attempts_fail_and_attempts_are_respected(self):
        code, calls, output, report, _ = self.run_warmup(
            [(0, ""), (1, "bad\n"), (0, ""), (0, ""), (1, "bad\n"), (0, ""),
             (0, ""), (1, "bad\n")], extra=["--attempts", "3"])
        self.assertEqual(code, 1)
        self.assertEqual(len(report["attempts"]), 3)
        self.assertEqual([c[0] for c in calls].count("install"), 3)
        self.assertFalse(report["success"])
        self.assertIn("FAILED after 3 attempt(s)", output)

    def test_install_without_success_text_fails(self):
        code, _, _, report, _ = self.run_warmup(
            [(0, ""), (0, "nothing\n")], extra=["--attempts", "1"])
        self.assertEqual(code, 1)
        self.assertFalse(report["attempts"][0]["success"])

    def test_dead_qemu_triggers_kill_and_reboot(self):
        code, calls, output, report, _ = self.run_warmup(
            [(0, ""), (1, "gone\n"), (0, ""), (0, "App install succeeded\n")],
            alive=[False, True, True])
        self.assertEqual(code, 0)
        self.assertEqual([c[0] for c in calls],
                         ["emu-set-location", "install", "kill", "emu-set-location", "install"])
        self.assertEqual(report["attempts"][0]["qemu_alive"], False)

    def test_failed_set_location_counts_as_attempt_and_is_retried(self):
        code, calls, _, report, _ = self.run_warmup(
            [(1, "refused\n"), (0, ""), (0, "App install succeeded\n")])
        self.assertEqual(code, 0)
        self.assertEqual([c[0] for c in calls],
                         ["emu-set-location", "kill", "emu-set-location", "install"])
        self.assertEqual(len(report["attempts"]), 2)

    def test_hung_boot_step_restarts_the_emulator(self):
        code, calls, output, report, _ = self.run_warmup(
            [(None, "\nTimed out after 120 s\n"), (0, ""), (0, "App install succeeded\n")])
        self.assertEqual(code, 0)
        self.assertEqual([c[0] for c in calls],
                         ["emu-set-location", "kill", "emu-set-location", "install"])
        self.assertIn("command timed out; restarting the emulator", output)

    def test_hung_install_restarts_the_emulator(self):
        code, calls, _, _, _ = self.run_warmup(
            [(0, ""), (None, "Timed out after 120 s\n"), (0, ""), (0, "App install succeeded\n")])
        self.assertEqual(code, 0)
        self.assertEqual([c[0] for c in calls],
                         ["emu-set-location", "install", "kill", "emu-set-location", "install"])

    def test_reset_reasons_are_printed(self):
        reasons = ["Safely rebooted due to Event Queue Full"]
        with patch.object(FakeCapture, "reset_reasons", lambda self: reasons):
            _, _, output, report, _ = self.run_warmup(
                [(0, ""), (1, "x\n"), (0, "App install succeeded\n")])
        self.assertIn("reset reason: Safely rebooted due to Event Queue Full", output)
        self.assertEqual(report["attempts"][0]["reset_reasons"], reasons)


class EmulatorStateTests(unittest.TestCase):
    def test_qemu_info_and_alive(self):
        with tempfile.TemporaryDirectory() as directory:
            state = Path(directory) / "pb.json"
            with patch.object(emulator_state, "STATE_FILE", state):
                self.assertIsNone(emulator_state.qemu_info("diorite"))
                self.assertIsNone(emulator_state.qemu_alive("diorite"))
                state.write_text("not json")
                self.assertIsNone(emulator_state.qemu_info("diorite"))
                import os
                state.write_text(json.dumps({"diorite": {"4.44": {"qemu": {
                    "pid": os.getpid(), "serial": 1234}}}, }))
                self.assertEqual(emulator_state.qemu_info("diorite")["serial"], 1234)
                self.assertIsNone(emulator_state.qemu_info("emery"))
                self.assertTrue(emulator_state.qemu_alive("diorite"))
                state.write_text(json.dumps({"diorite": {"4.44": {"qemu": {"pid": 2 ** 22 + 12345}}}}))
                self.assertFalse(emulator_state.qemu_alive("diorite"))

    def test_boots_reasons_and_tail(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "console.log"
            capture = emulator_state.ConsoleCapture("diorite", path)
            self.assertEqual(capture.boots(), 0)
            path.write_bytes(b"\x01\x02junk\nBooting firmware\nBoot bits: 0x1\n"
                             b"Safely rebooted due to Event Queue Full\n"
                             b"Safely rebooted due to Event Queue Full\n\xffBooting firmware\n")
            self.assertEqual(capture.boots(), 2)
            self.assertEqual(capture.reset_reasons(), [
                "Boot bits: 0x1", "Safely rebooted due to Event Queue Full"])
            self.assertEqual(emulator_state.printable_tail(path, 2),
                             "Safely rebooted due to Event Queue Full\nBooting firmware")
            self.assertEqual(emulator_state.printable_tail(Path(directory) / "none"), "")

    def test_capture_records_serial_output_and_gives_up_without_server(self):
        with tempfile.TemporaryDirectory() as directory:
            state = Path(directory) / "pb.json"
            server = socket.socket()
            server.bind(("127.0.0.1", 0))
            server.listen(1)
            state.write_text(json.dumps({"diorite": {"4.44": {"qemu": {
                "pid": 1, "serial": server.getsockname()[1]}}}}))
            path = Path(directory) / "console.log"
            with patch.object(emulator_state, "STATE_FILE", state):
                capture = emulator_state.ConsoleCapture("diorite", path)
                capture.start()
                client, _ = server.accept()
                client.sendall(b"Booting firmware\n")
                for _ in range(50):
                    if capture.boots():
                        break
                    import time
                    time.sleep(0.1)
                capture.stop()
                client.close()
                server.close()
                self.assertEqual(capture.boots(), 1)
                self.assertTrue(capture.connected)
                missing = emulator_state.ConsoleCapture("emery", path, connect_timeout=0)
                missing.start()
                missing.thread.join(3)
                self.assertFalse(missing.connected)


if __name__ == "__main__":
    unittest.main()
