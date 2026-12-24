#!/usr/bin/env python3
"""Deterministic, non-AI acceptance checks against the installed watch binary."""

import argparse
import csv
import datetime
import fnmatch
import importlib.util
import io
import json
import math
import os
from pathlib import Path
import re
import shutil
import signal
import struct
import subprocess
import time
import zipfile
from dataclasses import dataclass, replace

from PIL import Image

import emulator_state
import warmup

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "build/host-tests"
KINDS = {"sun": 0, "moon": 1, "planet": 2, "pluto": 3, "minor": 4}
SIZES = {"basalt": (144, 168), "chalk": (180, 180), "diorite": (144, 168),
         "emery": (200, 228), "flint": (144, 168), "gabbro": (260, 260)}
LOW_MEMORY_PLATFORMS = {"basalt", "chalk", "diorite", "flint"}
FATAL = re.compile(r"(?:ASTRO_ERROR|\bERROR\b|\bE\s+\d\d:\d\d:\d\d|"
                   r"app fault|app crash|assert(?:ion)? failed|panic|"
                   r"connection (?:refused|closed)|Traceback)", re.IGNORECASE)
# Matched on the message text: debug builds log without file:line (src/c/logging.h).
LOCATION_WARNING = re.compile(r"> Phone location error: [123]\b")
CLOCK_CHANGE_QUARANTINE = {}
# A hung firmware reboots about 6.5 s after it stops, then logs the cause: a case can fail first.
RESET_CAUSE_WAIT = 20
BASE_SETTINGS = {"CFG_LABEL_MODE": 0, "CFG_SHOW_TIME": 0, "CFG_SHOW_EVENT": 0,
                 "CFG_SHOW_MAG": 0, "CFG_USE_WEATHER": 0, "WX_CLEAR": 1,
                 "CFG_PRECISION": 0, "CFG_BANNER": 0, "CFG_INVERT": 0,
                 "CFG_MIN_ELEV_ENABLED": 0, "CFG_MAX_MAG_ENABLED": 0,
                 "CFG_TINT": 0, "CFG_PASS_ALERTS": 1, "TEST_CATALOG_FLAGS": 0, "CFG_HIDDEN_CATALOGS": b"\x00\x00"}
INTERACTIONS = {
    "ui-banner": ("navigation", "sanity"),
    "ui-repeat": ("navigation", "sanity"),
    "ui-flashlight": ("navigation", "sanity"),
    "ui-catalog-visibility": ("navigation", "sanity"),
    "ui-phone-catalog": ("navigation", "sanity"),
    "ui-ngc-list": ("navigation", "sanity"),
    "ui-custom-lists": ("navigation", "sanity"),
    "ui-favorites": ("navigation", "sanity"),
    "ui-satellite-elements": ("navigation", "sanity"),
    "ui-location-refresh": ("navigation", "sanity"),
    "ui-main-layout": ("display", "sanity"),
    "ui-weather": ("weather", "sanity"),
    "ui-fields": ("display", "comprehensive"),
    "ui-location-error": ("navigation", "comprehensive"),
    "ui-filter-elevation": ("filters", "comprehensive"),
    "ui-filter-no-match": ("filters", "comprehensive"),
    "ui-filter-bypass": ("filters", "comprehensive"),
    "ui-main-back": ("navigation", "comprehensive"),
}
GROUPS = ("pointing", "clock", "navigation", "weather", "display", "filters")


@dataclass(frozen=True)
class Case:
    name: str
    catalog: int
    object: int
    jd: float
    latitude: float
    longitude: float
    height: int
    refraction: bool
    expected: tuple
    tolerance: float = 0.08
    precise: bool = False
    inverted: bool = False


def command(args, **kwargs):
    result = subprocess.run(args, cwd=ROOT, text=True,
                            capture_output=True, timeout=120, **kwargs)
    if result.returncode:
        raise RuntimeError(f"{' '.join(args)} failed:\n{result.stdout}\n{result.stderr}")
    return result.stdout


def catalogs():
    registry = json.loads((ROOT / "catalogs/catalogs.json").read_text())
    return [list(csv.DictReader(line for line in (ROOT / "catalogs" / name).read_text()
                               .splitlines() if not line.startswith("#")))
            for name in registry["catalogs"]]


def catalog_ids():
    """Permanent catalog IDs in pack order, from the registry's catalog headers."""
    spec = importlib.util.spec_from_file_location("build_catalogs",
                                                  ROOT / "tools/build_catalogs.py")
    builder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(builder)
    registry = json.loads((ROOT / "catalogs/catalogs.json").read_text())
    return [builder.catalog_id(builder._read_catalog(ROOT / "catalogs" / name)[0]["id"])
            for name in registry["catalogs"]]


def hidden_list(*ids):
    """CFG_HIDDEN_CATALOGS payload: little-endian uint16 catalog IDs."""
    return b"".join(struct.pack("<H", catalog_id) for catalog_id in ids)


# A small catalog (one transfer chunk or two) and a larger one (about 40 chunks).
PHONE_SMALL_ROWS, PHONE_BIG_ROWS = 6, 160
# Platforms that hold catalogs from the phone: PHONE_CATALOG_PLATFORMS in wscript.
PHONE_CATALOG_PLATFORMS = ("emery", "gabbro")
# Platforms with satellites: SATELLITE_PLATFORMS in wscript. The debug identity logs the SAT lines.
SATELLITE_PLATFORMS = ("emery", "gabbro")
DEBUG_UUID = "7a86959b-99d5-4c48-b075-9ae23c165744"
# The next-pass footer (#107b, DESIGN section 9.4): the event field of TEST_DETAIL holds the full
# form (the main window drops " in" or falls back to a shorter "No pass" only to fit).
WEEKDAY = r"(?:Mon|Tue|Wed|Thu|Fri|Sat|Sun)"
PASS_COUNTDOWN = re.compile(r"(AOS|LOS) in (?:(\d+)m(\d\d)s|(\d+)h(\d\d)m)$")
PASS_CLOCK = re.compile(rf"AOS (?:{WEEKDAY} )?(\d{{2}}:\d\d|\d{{1,2}}:\d\d [AP]M)$")
PASS_NONE = re.compile(r"No pass within the next (?:\d+h|\d+ days)$")
PASS_TEXT = re.compile(f"(?:{PASS_COUNTDOWN.pattern}|{PASS_CLOCK.pattern}|{PASS_NONE.pattern}|Never rises$)")
# The debug build logs each finished search: kind (0 none, 1 never rises, 2 above, 3 next pass,
# 4 failed, 5 geosynchronous),
# evaluations, slices, milliseconds, AOS and LOS (UTC seconds) and the window searched (seconds);
# the next line holds the peak (UTC seconds) and the maximum elevation in hundredths of a degree
# (peak 0 and max -1: the peak of a pass under way is behind).
PASS_LOG = re.compile(r"Pass: kind (\d), (\d+) evals, (\d+) slices, (-?\d+) ms, "
                      r"aos (-?\d+) los (-?\d+) win (\d+)")
PEAK_LOG = re.compile(r"Pass peak: (-?\d+), max (-?\d+)")
# The right-hand footer text of a pass (the magnitude field of TEST_DETAIL): the maximum elevation.
PASS_MAX = re.compile("(\\d{1,2})\u00b0$")
# The pass alerts in the debug log: 300, 60 and 0 s before the AOS, and the peak.
PASS_ALERT_LOG = r"Pass alert(?:: | )(?:\d+ s|peak)(?: skipped: [A-Za-z ]+)?"
KITT_PEAK = {"LOC_LAT_E6": 31958300, "LOC_LON_E6": -111596700, "LOC_ALT_M": 2096,
             "LOC_ALT_VALID": 1, "LOC_ACC_M": 0, "LOC_SOURCE": 1}
GREENWICH = {"LOC_LAT_E6": 51477800, "LOC_LON_E6": -1500, "LOC_ALT_M": 46,
             "LOC_ALT_VALID": 1, "LOC_ACC_M": 0, "LOC_SOURCE": 1}
NORTH_50_2 = {**GREENWICH, "LOC_LAT_E6": 50200000}
SAT_LINE = re.compile(r"SAT (\d+) age=(-?\d+\.\d)h req=([01]) el=(-?\d+\.\d\d) az=(\d+\.\d\d)")


def phone_catalog_csv(slug, title, rows):
    lines = [f"# id: {slug}", f"# title: {title}", f"# short_title: {title}",
             "# provider: fixed", "# source: emulator test", "# license: CC0-1.0",
             "# hide_types: star",
             "id,name,ra_deg,dec_deg,mag,type"]
    lines += [f"{slug[:2].upper()}{n},{title} object {n},{(n * 7.3) % 360:.4f},"
              f"{((n * 3.1) % 120) - 60:.4f},5.0,star" for n in range(rows)]
    return "\n".join(lines) + "\n"


def host_positions(cases, objects):
    lines = []
    for case in cases:
        obj = objects[case.catalog][case.object]
        kind = KINDS[obj["kind"]] if "kind" in obj else -1
        values = [kind, int(obj.get("index", 0)), case.jd, case.latitude,
                  case.longitude, case.height, int(case.refraction)]
        # Match the catalog pack's fixed-point representation.
        values += [round(float(obj.get(key, 0)) * scale) / scale
                   for key, scale in (("ra_deg", 3600000), ("dec_deg", 3600000),
                                      ("pm_ra_mas_yr", 1), ("pm_dec_mas_yr", 1))]
        lines.append(" ".join(map(str, values)))
    output = command([str(HOST / "pointing_reference"),
                      str(ROOT / "resources/generated/ephemeris.bin")],
                     input="\n".join(lines) + "\n")
    positions = [tuple(map(float, line.split())) for line in output.splitlines()]
    if len(positions) != len(cases) or any(len(p) != 2 for p in positions):
        raise ValueError("Host oracle returned an incomplete result")
    return positions


def reference_cases(tier, objects):
    cases = []
    for i, row in enumerate(csv.reader(io.StringIO(
            command([str(HOST / "test_horizons"), "--references"])))):
        kind, index, jd, lat, lon, height, az, alt, refracted = map(float, row)
        obj = next(j for j, obj in enumerate(objects[0])
                   if KINDS[obj["kind"]] == kind and int(obj["index"]) == index)
        cases.append(Case(f"horizons-{i:03}", 0, obj, jd, lat, lon, int(height),
                          bool(refracted), (az, alt), 0.17 if kind == 4 else 0.08))
    stars = []
    for i, row in enumerate(csv.reader(io.StringIO(
            command([str(HOST / "test_core"), "--references"])))):
        ra, dec, pm_ra, pm_dec, jd, lat, lon, height, az, alt = map(float, row)
        obj = next(j for j, obj in enumerate(objects[1])
                   if float(obj["ra_deg"]) == ra and float(obj["dec_deg"]) == dec
                   and float(obj["pm_ra_mas_yr"]) == pm_ra
                   and float(obj["pm_dec_mas_yr"]) == pm_dec)
        stars.append(Case(f"erfa-{i:03}", 1, obj, jd, lat, lon, int(height),
                          False, (az, alt)))
    if tier == "sanity":
        # One of each moving-body category, both hemispheres, a star and a DSO.
        cases = [cases[i] for i in (0, 2, 6, 8, 11, 14)] + [stars[0]]
        baselines = [Case("dso-smoke", 2, 30, 2461041.5, 51.4779, 0, 0, False, ())]
    else:
        cases += stars
        baselines = []
        for site, (lat, lon, height) in enumerate(((51.4779, 0, 0),
                                                  (-30.169, -70.806, 2200),
                                                  (69.65, 18.9553, 30))):
            # Extend the independent vectors with CPU-parity checks for every
            # solar-system entry and representative extended/deep-sky objects.
            # Caldwell (catalog 4): C1 far north and C80 Omega Centauri.
            for cat, indices in ((0, range(len(objects[0]))), (2, (0, 30, 41, 101)),
                                 (4, (0, 79))):
                for obj in indices:
                    baselines.append(Case(f"host-{site}-{cat}-{obj}", cat, obj,
                                          2461041.5, lat, lon, height, False, ()))
    for case, position in zip(baselines, host_positions(baselines, objects)):
        cases.append(replace(case, expected=position))
    # Exercise both coordinate font sizes and colour themes on every platform.
    sample = cases[0]
    cases += [replace(sample, name="precise", precise=True),
              replace(sample, name="inverted", inverted=True)]
    return cases


def select_cases(tier, cases, patterns, groups):
    entries = [("live-clock-change", "clock")]
    entries += [(case.name, "display" if case.name in ("precise", "inverted") else "pointing")
                for case in cases]
    entries += [(name, group) for name, (group, minimum) in INTERACTIONS.items()
                if tier == "comprehensive" or minimum == "sanity"]
    for pattern in patterns:
        if not any(fnmatch.fnmatchcase(name, pattern) for name, _ in entries):
            raise ValueError(f"No {tier} case matches {pattern!r}")
    if not patterns and not groups:
        return entries
    selected = [(name, group) for name, group in entries
                if group in groups or any(fnmatch.fnmatchcase(name, pattern) for pattern in patterns)]
    if not selected:
        raise ValueError(f"No {tier} cases match the selected groups")
    return selected


def angle_error(actual, expected, circular=False):
    difference = actual - expected
    return abs(math.remainder(difference, 360) if circular else difference)


def fatal_error(log):
    return FATAL.search(LOCATION_WARNING.sub("location warning", log))


def fixture_message(case, timestamp):
    return {**BASE_SETTINGS, "LOC_LAT_E6": round(case.latitude * 1e6),
            "LOC_LON_E6": round(case.longitude * 1e6),
            "LOC_ALT_M": case.height, "LOC_ALT_VALID": 1, "LOC_ACC_M": 0,
            "LOC_SOURCE": 1, "LOC_TIME": timestamp,
            "CFG_REFRACTION": int(case.refraction),
            "CFG_PRECISION": int(case.precise), "CFG_INVERT": int(case.inverted)}


def validate_values(actual, expected, tolerance):
    if len(actual) != 2 or any(not math.isfinite(value) for value in actual):
        raise AssertionError(f"Invalid displayed coordinates: {actual}")
    errors = (angle_error(actual[0], expected[0], True),
              angle_error(actual[1], expected[1]))
    if max(errors) > tolerance:
        raise AssertionError(f"Displayed {actual}; expected {expected}; "
                             f"errors {errors}, limit {tolerance}")


def parse_angles(values, precise):
    digits = 2 if precise else 1
    if any(not re.fullmatch(rf"-?\d+\.\d{{{digits}}}\u00b0", value) for value in values):
        raise AssertionError(f"Wrong coordinate display format: {values}")
    angles = tuple(float(value[:-1]) for value in values)
    if not 0 <= angles[0] < 360 or not -90 <= angles[1] <= 90:
        raise AssertionError(f"Displayed coordinates are out of range: {values}")
    return angles


def screen_pattern(n):
    """TEST_SCREEN: banner, inverted, precise, label|az|alt |az_marker|alt_marker."""
    return (rf"TEST_SCREEN {n} (\d) (\d) (\d) ([^|\n]*)\|([^|\n]*)\|([^\r\n |]*) "
            rf"\|([^|\n]*)\|([^\r\n]*)")


def check_marker(marker):
    """The marker is empty, '(±<error>)' with the error from the 1-2.5-5 series, or '(>10)'."""
    if not re.fullmatch(r"|\(\u00b1(?:0\.0025|0\.005|0\.01|0\.025|0\.05|0\.1|0\.25|0\.5|1|2\.5|5|10)\)"
                        r"|\(>10\)", marker):
        raise AssertionError(f"Wrong error marker: {marker!r}")


def supports_precise_display(platform):
    return platform not in LOW_MEMORY_PLATFORMS


def validate_image(path, platform, rows, inverted):
    with Image.open(path) as source:
        image = source.convert("L")
    width, height = SIZES[platform]
    scale = 6
    if image.size != (width * scale, height * scale):
        raise AssertionError(f"Unexpected screenshot size: {image.size}")
    image = image.resize((width, height), Image.Resampling.NEAREST)
    if set(rows) != {0, 1}:
        raise AssertionError(f"Expected two rendered coordinate rows, got {rows}")
    for x, y, w, h in rows.values():
        if w <= 0 or h <= 0 or x < 0 or y < 0 or x + w > width or y + h > height:
            raise AssertionError(f"Coordinate row is clipped: {(x, y, w, h)}")
        if platform in ("chalk", "gabbro"):
            if abs(x + w / 2 - width / 2) > 1:
                raise AssertionError("Round coordinates are not centered")
        elif x + w != width - 4:
            raise AssertionError("Rectangular coordinates are not right-aligned")
        region = image.crop((x, y, x + w, y + h))
        histogram = region.histogram()
        ink = sum(histogram[129:] if inverted else histogram[:128])
        area = region.width * region.height
        if platform in ("chalk", "gabbro"):
            # Empty text-box corners can cross the circle; actual glyphs must not.
            ink = area = 0
            radius = width / 2
            for py in range(h):
                for px in range(w):
                    distance = math.hypot(x + px + 0.5 - radius, y + py + 0.5 - radius)
                    if distance >= radius - 1.5:
                        continue
                    value = region.getpixel((px, py))
                    foreground = value > 128 if inverted else value < 128
                    if foreground and distance > radius - 3:
                        raise AssertionError("Coordinate glyph touches the round display edge")
                    ink += foreground
                    area += 1
        if not area or not 0.05 < ink / area < 0.85:
            raise AssertionError("Coordinate row is blank or filled instead of rendered")
    if rows[0][1] + rows[0][3] >= rows[1][1]:
        raise AssertionError("Coordinate rows overlap")


def validate_main_layout(path, platform, rows, inverted):
    if platform in ("chalk", "gabbro"):
        return
    with Image.open(path) as source:
        image = source.convert("L").resize(SIZES[platform], Image.Resampling.NEAREST)
    width, _ = image.size
    top, bottom = (24, 200) if platform == "emery" else (20, 144)

    def foreground(x, y):
        pixel = image.getpixel((x, y))
        return pixel > 128 if inverted else pixel < 128

    for y in (top, bottom):
        for line in (y - 1, y, y + 1):
            count = sum(foreground(x, line) for x in range(width))
            if (line == y and count != width) or (line != y and count > width // 2):
                raise AssertionError(f"Separator at {y} is not one pixel thick")

    occupied = [y for y in range(top + 1, rows[0][1])
                if any(foreground(x, y) for x in range(width))]
    groups = []
    for y in occupied:
        if not groups or y > groups[-1][-1] + 1:
            groups.append([])
        groups[-1].append(y)
    if len(groups) != 2:
        raise AssertionError(f"Expected catalog and AZ ink above coordinates: {groups}")
    gaps = (groups[0][0] - top - 1, groups[1][0] - groups[0][-1] - 1,
            bottom - (rows[1][1] + rows[1][3]))
    if max(gaps) - min(gaps) > 4:
        raise AssertionError(f"Uneven main screen spacing: {gaps}")


class Emulator:
    log_offset = 0  # logs() starts here: the end of app.log at the last start()

    def __init__(self, platform, pbw, output, appinfo):
        self.platform, self.pbw, self.output = platform, pbw, output
        self.keys, self.uuid = appinfo["appKeys"], appinfo["uuid"]
        self.sequence = 0
        self.selection = None
        self.details = None
        self.banner_message = None
        self.reference_timestamp = None
        self.reference_applied_at = None
        self.process = None
        self.log_path = output / "app.log"
        self.log_file = None
        self.commands = (output / "commands.log").open("w")
        self.console = None
        self.qemu_was_running = None
        self.boot_baseline = 0
        # Set when warmup.py has just installed this PBW: see start().
        self.skip_install = False
        self.env = {**os.environ, "PYTHONUNBUFFERED": "1"}

    def args(self, action, *args):
        return ["pebble", action, "--emulator", self.platform, "--vnc", *map(str, args)]

    def run(self, action, *args):
        args = self.args(action, *args)
        self.commands.write(" ".join(args) + "\n")
        self.commands.flush()
        result = subprocess.run(args, cwd=ROOT, env=self.env, text=True,
                                stdout=self.commands, stderr=subprocess.STDOUT,
                                timeout=120)
        self.commands.flush()
        if result.returncode:
            raise RuntimeError(f"{action} failed; see {self.output / 'commands.log'}")

    def screenshot(self, image, scale=6):
        args = self.args("screenshot", "--scale", scale, "--no-open", image)
        for attempt in range(2):
            self.commands.write(" ".join(args) + "\n")
            self.commands.flush()
            try:
                result = subprocess.run(args, cwd=ROOT, env=self.env, text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        timeout=120)
            except subprocess.TimeoutExpired as error:
                if error.stdout:
                    output = error.stdout
                    if isinstance(output, bytes):
                        output = output.decode(errors="replace")
                    self.commands.write(output)
                    self.commands.flush()
                raise
            self.commands.write(result.stdout)
            self.commands.flush()
            if not result.returncode:
                return
            if (attempt == 0 and
                    'libpebble2/services/screenshot.py' in result.stdout and
                    re.search(r"^libpebble2\.exceptions\.TimeoutError\s*$",
                              result.stdout, re.MULTILINE)):
                self.commands.write("Retrying screenshot after protocol timeout\n")
                self.commands.flush()
                print(f"{self.platform}: retrying screenshot after protocol timeout", flush=True)
                time.sleep(0.5)
                continue
            raise RuntimeError(f"screenshot failed; see {self.output / 'commands.log'}")

    def message(self, values):
        # Byte-array values (libpebble2 ByteArray) go with --bytes; the rest are integers.
        ints = [f"{self.keys[key]}={value}" for key, value in values.items()
                if not isinstance(value, bytes)]
        blobs = [f"{self.keys[key]}={value.hex()}" for key, value in values.items()
                 if isinstance(value, bytes)]
        self.run("send-app-message", "--app-uuid", self.uuid, "--int", *ints,
                 *(["--bytes", *blobs] if blobs else []))

    def logs(self):
        return self.log_path.read_bytes()[self.log_offset:].decode(errors="replace")

    def wait(self, pattern, timeout=30):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            log = self.logs()
            if fatal_error(log):
                raise AssertionError(f"App/emulator error in {self.log_path}")
            match = re.search(pattern, log)
            if match:
                return match
            if self.process.poll() is not None:
                raise RuntimeError("Emulator log connection exited unexpectedly")
            time.sleep(0.05)
        raise TimeoutError(f"No matching emulator response: {pattern}")

    def start(self, restart=False):
        self.qemu_was_running = emulator_state.qemu_alive(self.platform)
        # A restart appends, so the first attempt's evidence is kept.
        self.console = emulator_state.ConsoleCapture(self.platform, self.output / "console.log",
                                                     append=restart)
        self.boot_baseline = self.console.boots() if restart else 0
        self.console.start()
        self.log_file = self.log_path.open("a" if restart else "w")
        # Old errors and responses must not decide a retry.
        self.log_offset = self.log_path.stat().st_size
        if self.skip_install:
            # On diorite, an install with --logs right after the warm-up's install
            # resets the firmware far more often than a plain install, so attach
            # the log stream and restart the already installed app instead.
            self.process = subprocess.Popen(self.args("logs"), cwd=ROOT, env=self.env,
                                            stdout=self.log_file, stderr=subprocess.STDOUT,
                                            start_new_session=True)
            time.sleep(2)
            if self.process.poll() is not None:
                raise RuntimeError("Emulator log connection exited unexpectedly")
            self.set_app_running(False)
            self.set_app_running(True)
        else:
            self.process = subprocess.Popen(self.args("install", self.pbw, "--logs"),
                                            cwd=ROOT, env=self.env, stdout=self.log_file,
                                            stderr=subprocess.STDOUT, start_new_session=True)
            self.wait(r"App install succeeded", timeout=120)
        time.sleep(1)
        self.configure()

    def configure(self):
        # Back exits the app unless a banner/notice is actually visible.
        screen, _, _ = self.capture(BASE_SETTINGS)
        if screen[0] == "1":
            self.run("emu-button", "click", "back")
            self.capture()

    def set_app_running(self, running):
        action = "Start" if running else "Stop"
        marker = "TEST_APP_START_SENT" if running else "TEST_APP_STOPPED"
        script = f"""def control():
    import time
    from uuid import UUID
    from libpebble2.exceptions import TimeoutError as ProtocolTimeout
    target = UUID({self.uuid!r})
    pebble.send_packet(protocol.AppRunState(data=protocol.AppRunState{action}(uuid=target)))
    if {running!r}:
        print({marker!r})
        return
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        try:
            state = pebble.send_and_read(protocol.AppRunState(data=protocol.AppRunStateRequest()), protocol.AppRunState, timeout=5)
        except ProtocolTimeout:
            print("Waiting for app run-state acknowledgement", flush=True)
            continue
        active = isinstance(state.data, protocol.AppRunStateStart) and state.data.uuid == target
        if active == {running!r}:
            print({marker!r})
            return
        time.sleep(0.1)
    raise RuntimeError("App did not reach the requested run state")

control()
"""
        args = self.args("repl")
        self.commands.write(" ".join(args) + f" # app {action.lower()}\n")
        self.commands.flush()
        result = subprocess.run(args, input=script, cwd=ROOT, env=self.env, text=True,
                                capture_output=True, timeout=60)
        self.commands.write(result.stdout + result.stderr)
        self.commands.flush()
        # The SDK REPL exits zero even when an executed statement raises.
        if result.returncode or marker not in result.stdout:
            raise RuntimeError(f"App {action.lower()} failed; see {self.output / 'commands.log'}")

    def capture(self, values=None):
        self.sequence += 1
        self.message({**(values or {}), "TEST_CAPTURE": self.sequence})
        return self.read_capture(self.sequence)

    def read_capture(self, n):
        screen = self.wait(screen_pattern(n))
        target = self.wait(rf"TEST_TARGET {n} (\d+) (\d+) (\d+)")
        detail = self.wait(rf"TEST_DETAIL {n} (\d) (\d) (\d) ([^|\n]*)\|([^|\n]*)\|"
                           rf"([^|\n]*)\|([^|\n]*)\|([^\r\n]*)")
        self.details = detail.groups()
        self.banner_message = (self.wait(rf"TEST_BANNER {n} ([^\r\n]*)").group(1)
                               if screen.group(1) == "1" else None)
        rows = {int(row[0]): tuple(map(int, row[1:])) for row in
                re.findall(rf"TEST_ROW {n} (\d) (-?\d+) (-?\d+) (\d+) (\d+)", self.logs())}
        selection = tuple(map(int, target.groups()))
        self.selection = selection[:2]
        return screen.groups(), selection, rows

    def quick_interactions(self, actions):
        requests = []
        commands = []
        for action in actions:
            if action[0] == "capture":
                self.sequence += 1
                requests.append(self.sequence)
                commands.append(("capture", self.sequence))
            else:
                commands.append(action)
        script = f"""
import time
from pathlib import Path
from uuid import UUID
from pebble_tool.commands.emucontrol import send_data_to_qemu
from libpebble2.communication.transports.qemu.protocol import QemuButton
from libpebble2.services.appmessage import AppMessageService, Int32
service = AppMessageService(pebble)
buttons = {{"back": QemuButton.Button.Back, "up": QemuButton.Button.Up,
           "select": QemuButton.Button.Select, "down": QemuButton.Button.Down}}
try:
    for action in {commands!r}:
        if action[0] == "capture":
            service.send_message(UUID({self.uuid!r}), {{{self.keys["TEST_CAPTURE"]!r}: Int32(action[1])}})
            deadline = time.monotonic() + 10
            while f"TEST_DETAIL {{action[1]}} " not in Path({str(self.log_path)!r}).read_text(errors="replace"):
                if time.monotonic() >= deadline:
                    raise TimeoutError("Interaction capture did not render")
                time.sleep(0.05)
        elif action[0] == "click":
            send_data_to_qemu(pebble.transport, QemuButton(state=buttons[action[1]]))
            time.sleep(action[2])
            send_data_to_qemu(pebble.transport, QemuButton(state=0))
            time.sleep(0.15)
        elif action[0] == "press":
            send_data_to_qemu(pebble.transport, QemuButton(state=buttons[action[1]]))
        elif action[0] == "release":
            send_data_to_qemu(pebble.transport, QemuButton(state=0))
            time.sleep(0.15)
        elif action[0] == "wait":
            time.sleep(action[1])
        elif action[0] == "assert-stopped":
            state = pebble.send_and_read(
                protocol.AppRunState(data=protocol.AppRunStateRequest()),
                protocol.AppRunState, timeout=5)
            if isinstance(state.data, protocol.AppRunStateStart):
                if state.data.uuid == UUID({self.uuid!r}):
                    raise AssertionError("Back did not exit the app")
            elif not isinstance(state.data, protocol.AppRunStateStop):
                raise AssertionError("Unexpected app run-state response")
        else:
            raise ValueError("Unknown interaction")
finally:
    send_data_to_qemu(pebble.transport, QemuButton(state=0))
    service.shutdown()
print("TEST_INTERACTIONS_COMPLETE")
"""
        args = self.args("repl")
        self.commands.write(" ".join(args) + f" # interactions {commands!r}\n")
        self.commands.flush()
        result = subprocess.run(args, input=f"exec({script!r})\n", cwd=ROOT, env=self.env,
                                text=True, capture_output=True, timeout=60)
        self.commands.write(result.stdout + result.stderr)
        self.commands.flush()
        if result.returncode or "TEST_INTERACTIONS_COMPLETE" not in result.stdout:
            raise RuntimeError(f"Interaction sequence failed; see {self.output / 'commands.log'}")
        captures = []
        for request in requests:
            screen, target, rows = self.read_capture(request)
            captures.append((screen, target, rows, self.details, self.banner_message))
        return captures

    def navigate(self, catalog, obj, objects):
        current_cat, current_obj = self.selection
        for _ in range((catalog - current_cat) % len(objects)):
            self.run("emu-button", "click", "select")
        if current_cat != catalog:
            _, (current_cat, current_obj, _), _ = self.capture()
        if current_cat != catalog:
            raise AssertionError("Catalog button navigation did not reach the target")
        count = len(objects[catalog])
        for _ in range(count):
            down, up = (obj - current_obj) % count, (current_obj - obj) % count
            if not down and not up:
                return
            button, repeat = ("down", down) if down <= up else ("up", up)
            self.run("emu-button", "click", button, "--repeat", repeat, "--interval", 500)
            deadline = time.monotonic() + 30
            previous = current_obj
            while time.monotonic() < deadline:
                _, (current_cat, current_obj, _), _ = self.capture()
                if current_cat != catalog:
                    raise AssertionError("Navigation changed the catalog unexpectedly")
                if current_obj != previous:
                    break
            if current_obj == previous:
                raise AssertionError("Object navigation did not advance")
        if current_obj != obj:
            raise AssertionError("Object navigation did not reach the target")

    def check_clock_change(self, cases, objects):
        case = cases[0]
        self.navigate(case.catalog, case.object, objects)
        _, (_, _, before), _ = self.capture()
        _, (_, _, before), _ = self.capture(fixture_message(case, before))
        changes = []
        steps = [(c, round((c.jd - 2440587.5) * 86400), False) for c in cases[:2]]
        steps += [(cases[1], -120, True), (cases[1], 180 * 86400, True)]
        for case, value, relative in steps:
            self.navigate(case.catalog, case.object, objects)
            timestamp = before + value if relative else value
            self.run("emu-set-time", "--utc", timestamp)
            _, (catalog, obj, observed), _ = self.capture(fixture_message(case, timestamp))
            if (catalog, obj) != (case.catalog, case.object) or abs(observed - timestamp) > 5:
                raise AssertionError("App did not survive/apply a live UTC clock change")
            changes.append({"before": before, "requested": timestamp, "timestamp": observed})
            before = observed
        return {"case": "live-clock-change", "changes": changes}

    def set_reference_time(self, timestamp, live_clock):
        if not live_clock and self.reference_timestamp == timestamp and self.reference_applied_at is not None:
            return self.reference_applied_at
        if not live_clock:
            # Quarantined live-clock regression: set fixtures only with the app stopped.
            self.set_app_running(False)
        self.run("emu-set-time", "--utc", timestamp)
        applied_at = time.monotonic()
        if not live_clock:
            self.set_app_running(True)
            time.sleep(1)
            # A renderer capture confirms readiness; legacy startup state queries can time out.
            self.configure()
            self.reference_timestamp = timestamp
            self.reference_applied_at = applied_at
        return applied_at

    def check(self, case, objects, live_clock=True):
        timestamp = round((case.jd - 2440587.5) * 86400)
        if live_clock:
            self.navigate(case.catalog, case.object, objects)
        applied_at = self.set_reference_time(timestamp, live_clock)
        if not live_clock:
            self.navigate(case.catalog, case.object, objects)
        values = fixture_message(case, timestamp + round(time.monotonic() - applied_at))
        screen, target, rows = self.capture(values)
        deadline = time.monotonic() + 10

        def clock_pending():
            return abs(target[2] - (timestamp + time.monotonic() - applied_at)) > 5

        # A set time can reach the app late while it is busy computing (a neighbour
        # prefetch takes over 1 s on a slow debug emulator), so allow it a few seconds.
        while (screen[0] == "1" or clock_pending()) and time.monotonic() < deadline:
            screen, target, rows = self.capture()
        catalog, obj, observed_time = target
        if clock_pending():
            raise AssertionError("Emulator did not apply reference UTC time")
        image = self.output / f"{case.name}.png"
        self.screenshot(image)
        banner, inverted, precise, label, az, alt, az_marker, alt_marker = screen
        check_marker(az_marker)
        check_marker(alt_marker)
        expected_label = objects[case.catalog][case.object]["id"] or objects[case.catalog][case.object]["name"]
        if (catalog, obj, banner, inverted, precise, label) != (
                case.catalog, case.object, "0", str(int(case.inverted)),
                str(int(case.precise)), expected_label):
            raise AssertionError(f"Wrong screen/selection: {screen}, {catalog}, {obj}")
        displayed = parse_angles((az, alt), case.precise)
        # Correct the observed epoch offset using the host model; retain the independent
        # Horizons/ERFA error at the original reference epoch.
        now = replace(case, jd=2440587.5 + observed_time / 86400)
        original, current = host_positions([case, now], objects)
        expected = tuple(ref + delta - base for ref, delta, base in
                         zip(case.expected, current, original))
        validate_values(displayed, expected, case.tolerance)
        validate_image(image, self.platform, rows, case.inverted)
        if fatal_error(self.logs()):
            raise AssertionError("App error detected after screenshot")
        return {"case": case.name, "displayed": displayed, "expected": expected,
                "formatted": [az, alt], "markers": [az_marker, alt_marker], "label": label, "rows": rows,
                "tolerance": case.tolerance, "timestamp": observed_time}

    def check_catalog_visibility(self, objects):
        """Hidden catalogs are skipped by Select both ways and keep their saved object."""
        ids = catalog_ids()
        if len(ids) < 6:
            raise AssertionError("Expected at least six catalogs")
        sol, stars, messier, finest, caldwell, constellations, favorites = range(7)
        if len(ids) != 7:
            raise AssertionError("Expected seven catalogs (Favorites last)")
        saved_object = 5
        self.navigate(messier, saved_object, objects)
        # Hiding the catalog on screen does not move away from it.
        self.capture({"CFG_HIDDEN_CATALOGS": hidden_list(ids[messier], ids[caldwell], ids[constellations], ids[favorites])})
        if self.selection != (messier, saved_object):
            raise AssertionError(f"Hiding the active catalog changed the selection: {self.selection}")
        forward = [capture[1][0] for capture in self.quick_interactions(
            [action for _ in range(5) for action in (("click", "select", 0.1), ("capture",))])]
        # Messier is skipped on the way in, then Messier, Caldwell, Constellations and Favorites
        # (hidden too: it is the last catalog) on every pass.
        if forward != [finest, sol, stars, finest, sol]:
            raise AssertionError(f"Select visited {forward}, expected Finest NGC, Solar System, "
                                 "Stars, Finest NGC, Solar System")
        self.capture({"CFG_BANNER": 1})
        captures = self.quick_interactions([
            ("click", "select", 0.1), ("capture",),
            ("click", "select", 0.9), ("capture",),
            ("click", "select", 0.9), ("capture",),
            ("click", "select", 0.9), ("capture",),
        ])
        backward = [capture[1][0] for capture in captures]
        if backward != [stars, sol, finest, stars]:
            raise AssertionError(f"Long Select on the banner visited {backward}, expected "
                                 "Stars, Solar System, Finest NGC, Stars")
        # Showing Messier again brings back its saved object.
        self.capture({"CFG_HIDDEN_CATALOGS": hidden_list(ids[caldwell], ids[constellations], ids[favorites])})
        _, (catalog, obj, _), _, _, _ = self.quick_interactions([
            ("click", "select", 0.1), ("capture",)])[0]
        if (catalog, obj) != (messier, saved_object):
            raise AssertionError(f"Messier opened at {(catalog, obj)}, expected its saved "
                                 f"object {saved_object}")
        # Relaunch with the active catalog hidden: the next shown catalog opens, and the
        # list survived the restart.
        self.capture({"CFG_HIDDEN_CATALOGS": hidden_list(ids[messier], ids[finest], ids[caldwell], ids[favorites])})
        self.set_app_running(False)
        self.set_app_running(True)
        time.sleep(1)
        _, (catalog, _, _), _ = self.capture()
        if catalog != constellations:
            raise AssertionError(f"Relaunch with Messier hidden opened catalog {catalog}, "
                                 f"expected Constellations ({constellations})")
        self.capture(BASE_SETTINGS)
        self.capture({"CFG_BANNER": 0})
        # Messier was hidden while saved as active; showing it again returns its object.
        _, (catalog, obj, _), _, _, _ = self.quick_interactions([
            ("click", "select", 0.1), ("click", "select", 0.1), ("click", "select", 0.1),
            ("click", "select", 0.1), ("capture",)])[0]  # Constellations, Favorites, Solar, Stars, Messier
        if (catalog, obj) != (messier, saved_object):
            raise AssertionError(f"Messier opened at {(catalog, obj)} after relaunch, "
                                 f"expected {saved_object}")

    def set_phone_catalogs(self, items, mute=False):
        """Replaces the catalogs the phone holds with `items` (id, csv) and sends the directory.

        The phone side has a test hook for this: a settings page response with a
        "phoneCatalogs" list (src/pkjs/index.js). With `mute` the phone side then ignores the
        watch's catalog requests, like a phone that is out of reach. (The emulator's own
        Bluetooth switch cannot be used: the pebble tool cannot talk to the watch while it is
        off, so nothing could be driven or read until it was on again.)
        """
        self.inject_settings_response(
            {"phoneCatalogs": [{"id": item[0], "csv": item[1]} for item in items], "mute": mute},
            f"phone catalogs {[item[0] for item in items]}")

    def inject_settings_response(self, payload, label):
        """Gives the phone side a settings page response made of `payload` (test hooks only)."""
        import urllib.parse
        response = urllib.parse.quote(json.dumps(payload))
        script = f"""def inject():
    from libpebble2.communication.transports.websocket import MessageTargetPhone
    import time
    from libpebble2.communication.transports.websocket.protocol import AppConfigResponse, AppConfigSetup, WebSocketPhonesimAppConfig
    # The phone simulator takes a response only while it has a settings page open.
    pebble.transport.send_packet(WebSocketPhonesimAppConfig(config=AppConfigSetup()), target=MessageTargetPhone())
    time.sleep(3)
    pebble.transport.send_packet(WebSocketPhonesimAppConfig(config=AppConfigResponse(data={response!r})), target=MessageTargetPhone())
    print("TEST_PHONE_CATALOGS_SENT", flush=True)

inject()
"""
        args = self.args("repl")
        self.commands.write(" ".join(args) + f" # {label}\n")
        self.commands.flush()
        result = subprocess.run(args, input=script, cwd=ROOT, env=self.env, text=True,
                                capture_output=True, timeout=60)
        self.commands.write(result.stdout + result.stderr)
        self.commands.flush()
        if result.returncode or "TEST_PHONE_CATALOGS_SENT" not in result.stdout:
            raise RuntimeError(f"Settings response injection failed; see {self.output / 'commands.log'}")
        time.sleep(3)

    def set_satellites(self, omms, mute=False):
        """Turns satellites on with the satellites of the OMM objects `omms` (an NORAD number
        stands for a satellite the phone has no elements for yet); an empty list turns them off.

        The phone side has a test hook for this (satellitesFromResponse in src/pkjs/index.js): the
        emulator's phone cannot reach CelesTrak, so it seeds the cache instead of fetching.
        """
        self.inject_settings_response({"satellitesTest": {"omm": omms, "mute": mute}},
                                      f"satellites {[o if isinstance(o, int) else o['NORAD_CAT_ID'] for o in omms]}")

    def set_phone_favorites(self, refs, mute=False):
        """Replaces the phone's Favorites list with `refs` ((catalog id, object id) pairs).

        Test hook in src/pkjs/index.js (favoritesFromResponse). With `mute` the phone ignores
        FAV_SET and FAV_REQUEST until the next hook call without it.
        """
        self.inject_settings_response(
            {"favorites": [{"catalogId": c, "objectId": o} for c, o in refs], "mute": mute},
            f"phone favorites {refs} mute={mute}")

    def persist_writes(self, n=None):
        """Cache writes the app has made, as of capture `n` (the latest by default)."""
        found = re.findall(rf"TEST_PERSIST {n if n is not None else r'\d+'} (\d+) (\d+)", self.logs())
        if not found:
            raise AssertionError("No TEST_PERSIST line in the app log")
        return int(found[-1][0])

    def select_quickly(self, count):
        """Select `count` times faster than the catalog hold time, capturing after each click.

        Returns the last capture; self.visited holds the catalog index after every click.
        """
        captures = self.quick_interactions(
            [action for _ in range(count) for action in (("click", "select", 0.1), ("capture",))])
        self.visited = [capture[1][0] for capture in captures]
        return captures[-1]

    def check_phone_catalog(self, objects):
        """Phone catalogs: load, cycle, restart, cache and an unreachable phone (#101).

        The other platforms hold none: the phone must send them nothing and Select must cycle
        the built-in catalogs only.
        """
        count = len(objects)
        small, big = count, count + 1
        # New IDs each run: copies of earlier runs stay cached on the watch (and would open
        # without a transfer) until they are replaced.
        base = 0x8000 + (int(time.time()) % 0x3000) * 2
        phone_cache_id, phone_big_id = base, base + 1
        supported = self.platform in PHONE_CATALOG_PLATFORMS
        small_csv = phone_catalog_csv("phone_small", "Small", PHONE_SMALL_ROWS)
        big_csv = phone_catalog_csv("phone_big", "Big", PHONE_BIG_ROWS)
        try:
            self.set_phone_catalogs([])  # a failed earlier run may have left some
            self.capture({"CFG_BANNER": 0})
            self.navigate(0, 0, objects)
            # Hidden catalogs are skipped, so count the clicks of one full cycle.
            visible = 0
            while visible < count:
                visible += 1
                self.select_quickly(1)
                if self.selection[0] == 0:
                    break
            if not supported:
                # The phone sends no directory and the cycle is unchanged.
                self.set_phone_catalogs([(phone_cache_id, small_csv)])
                self.select_quickly(visible)
                if self.selection[0] != 0 or "TEST_PERSIST" in self.logs():
                    raise AssertionError("A watch without phone catalogs listed one: "
                                         f"{self.selection}")
                return
            # (a) The phone's directory adds a catalog after the built-ins; Select loads it.
            self.set_phone_catalogs([(phone_cache_id, small_csv)])
            self.select_quickly(visible)
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline:
                time.sleep(1)
                _, (catalog, _, _), _ = self.capture()
                if catalog == small and self.persist_writes() and self.selection[0] == small:
                    break
            if self.selection[0] != small:
                raise AssertionError(f"Select did not open the phone catalog: {self.selection}")
            written = self.persist_writes()
            if not written:
                raise AssertionError("Loading the phone catalog wrote nothing to the cache")
            # Back to a built-in and again to the phone catalog: the cached copy opens at once
            # and nothing is written.
            self.select_quickly(1)
            if self.selection[0] != 0:
                raise AssertionError("Select after the last catalog did not wrap to the first")
            self.select_quickly(visible)
            time.sleep(2)
            self.capture()
            if self.selection[0] != small or self.persist_writes() != written:
                raise AssertionError("Reopening the cached phone catalog wrote or did not open: "
                                     f"{self.selection}, {self.persist_writes()} writes, "
                                     f"expected {written}")
            # It survives an app restart.
            self.set_app_running(False)
            self.set_app_running(True)
            time.sleep(1)
            self.capture()
            if self.selection[0] != small or self.persist_writes() != 0:
                raise AssertionError("The phone catalog did not survive a restart without writes: "
                                     f"{self.selection}, {self.persist_writes()} writes")
            # The restarted phone side sent its own settings: show every catalog again.
            self.capture(BASE_SETTINGS)
            # (d) A second, uncached catalog: Select passes it faster than the hold time, so
            # nothing is requested or written.
            self.set_phone_catalogs([(phone_cache_id, small_csv), (phone_big_id, big_csv)])
            self.capture()
            written = self.persist_writes()
            self.set_phone_catalogs([(phone_cache_id, small_csv), (phone_big_id, big_csv)])
            self.capture()
            if self.persist_writes() != written:
                raise AssertionError("Re-sending an unchanged directory wrote to the cache")
            self.select_quickly(2)
            time.sleep(2.5)
            self.capture()
            if self.selection[0] != 0 or self.persist_writes() != written:
                raise AssertionError("Passing an uncached catalog loaded or wrote: "
                                     f"{self.selection}, {self.persist_writes()} writes, "
                                     f"expected {written}")
            # (b) Phone out of reach: the cached catalog opens at once. The uncached one is
            # requested after the hold time, gets no answer and says "Phone needed".
            self.set_phone_catalogs([(phone_cache_id, small_csv), (phone_big_id, big_csv)],
                                    mute=True)
            self.capture()
            written = self.persist_writes()
            self.select_quickly(visible + 1)  # through the small catalog to the big one
            if self.visited[-2] != small:
                raise AssertionError(f"The cached catalog did not open offline: {self.visited}")
            time.sleep(1.5)
            self.screenshot(self.output / "loading.png")
            # The request times out after 5 s and the notice is up for 1 s: capture every
            # quarter second for 12 s.
            banners = [capture[4] or "" for capture in self.quick_interactions(
                [("wait", 0.25), ("capture",)] * 40)]
            if not any("Phone" in text for text in banners):
                raise AssertionError(f"Expected the Phone needed banner: {banners}")
            self.capture()
            if self.selection[0] != small or self.persist_writes() != written:
                raise AssertionError("The uncached catalog opened or wrote with no phone: "
                                     f"{self.selection}, {self.persist_writes()} writes")
            # (c) The phone answers again: the second catalog is fetched and opens.
            self.set_phone_catalogs([(phone_cache_id, small_csv), (phone_big_id, big_csv)])
            self.select_quickly(visible + 1)  # round from the big catalog to the small one
            self.select_quickly(1)
            deadline = time.monotonic() + 45
            while time.monotonic() < deadline and self.selection[0] != big:
                time.sleep(1)
                self.capture()
            if self.selection[0] != big or self.persist_writes() <= written:
                raise AssertionError(f"The second catalog did not load: {self.selection}, "
                                     f"{self.persist_writes()} writes, was {written}")
            self.check_reference_list(objects, base + 2, visible)
        finally:
            self.set_phone_catalogs([])
            self.capture(BASE_SETTINGS)
        if self.selection[0] >= count:
            raise AssertionError(f"Removing the phone catalogs left catalog {self.selection[0]} open")

    def check_reference_list(self, objects, phone_id, visible):
        """A list that mixes its own object with references to built-in ones (#8).

        `visible` is the number of built-in catalogs Select cycles through.
        """
        ids, count = catalog_ids(), len(objects)
        rows = [objects[0][4], objects[2][30]]  # a planet and a Messier object
        csv_text = "\n".join(
            ["# id: phone_mixed", "# title: Mixed", "# short_title: Mixed", "# provider: fixed",
             "# flags: bypass_filters", "id,name,ra_deg,dec_deg,mag,type,ref",
             "MX1,Own object,83.8,-5.4,4.0,nebula,", f",,,,,,{ids[0]}:4", f",,,,,,{ids[2]}:30"]) + "\n"
        self.set_phone_catalogs([(phone_id, csv_text)])
        # The open catalog left the directory, so the first one opens. The list is not cached: stop
        # on it and wait, because another Select would pass it.
        deadline = time.monotonic() + 15
        while self.capture()[1][0] != 0:
            if time.monotonic() >= deadline:
                raise AssertionError(f"Expected the first catalog, got {self.selection}")
            time.sleep(0.5)
        self.select_quickly(visible)
        settings = {**BASE_SETTINGS, "CFG_LABEL_MODE": 1}
        expected = ["Own object"] + [row["name"] or row["id"] for row in rows]
        deadline = time.monotonic() + 30
        labels = []
        while len(labels) < len(expected) and time.monotonic() < deadline:
            screen, (catalog, obj, _), _ = self.capture(settings)
            if catalog != count or screen[0] != "0" or obj != len(labels):
                time.sleep(0.5)  # the list is loading, or a planet is being calculated
                continue
            labels.append(screen[3])
            if len(labels) < len(expected):
                self.quick_interactions([("click", "down", 0.1)])
        if labels != expected:
            raise AssertionError(f"The mixed list shows {labels}, expected {expected}")
        # Hold Up on a reference adds the object it names; a second one removes it again.
        for text in ("Added to Favorites", "Removed from Favorites"):
            banner = self.long_up()
            if banner != text:
                raise AssertionError(f"Hold Up on a reference: {banner!r}, expected {text!r}")
            time.sleep(1.5)

    def save_ngc_settings(self, enabled, ids):
        """Saves the settings page with only the NGC/IC controls filled in, as Clay returns them."""
        self.inject_settings_response({"NGC": {"value": enabled}, "NGC_IDS": {"value": ids}},
                                      f"NGC/IC {enabled} {ids!r}")

    def check_ngc_list(self, objects):
        """The NGC/IC list of the settings page (#6): its catalog, its objects, no Favorites, a restart.

        The platforms without phone catalogs must get nothing.
        """
        count = len(objects)
        supported = self.platform in PHONE_CATALOG_PLATFORMS
        try:
            self.set_phone_catalogs([])  # a failed earlier run may have left some
            self.save_ngc_settings(False, "")
            self.capture({"CFG_BANNER": 0})
            self.navigate(0, 0, objects)
            visible = 0
            while visible < count:
                visible += 1
                self.select_quickly(1)
                if self.selection[0] == 0:
                    break
            self.save_ngc_settings(True, "NGC7331, IC 434, 891")
            self.select_quickly(visible)
            if not supported:
                if self.selection[0] != 0 or "TEST_PERSIST" in self.logs():
                    raise AssertionError(f"A watch without phone catalogs listed one: {self.selection}")
                return
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline and self.selection[0] != count:
                time.sleep(1)
                self.capture()
            if self.selection[0] != count:
                raise AssertionError(f"Select did not open the NGC/IC catalog: {self.selection}")
            found = []
            for _ in range(3):
                screen, (catalog, obj, _), _ = self.capture()
                found.append((catalog, obj, screen[3]))  # the object label, the ID here
                self.run("emu-button", "click", "down")
            if found != [(count, 0, "NGC 7331"), (count, 1, "IC 434"), (count, 2, "NGC 891")]:
                raise AssertionError(f"Wrong NGC/IC objects: {found}")
            _, (_, obj, _), _ = self.capture()
            if obj != 0:
                raise AssertionError(f"The NGC/IC catalog holds more than 3 objects: {obj}")
            self.screenshot(self.output / "ngc.png")
            # Favorites holds built-in objects only: long-press Up on an NGC/IC object says so.
            banner = self.long_up()
            if banner != "Not supported in Favorites":
                raise AssertionError(f"Expected the unsupported Favorites banner, got {banner!r}")
            self.set_app_running(False)
            self.set_app_running(True)
            time.sleep(1)
            self.capture()
            if self.selection[0] != count or self.persist_writes() != 0:
                raise AssertionError("The NGC/IC catalog did not survive a restart without writes: "
                                     f"{self.selection}, {self.persist_writes()} writes")
        finally:
            self.save_ngc_settings(False, "")
            self.capture(BASE_SETTINGS)
        if self.selection[0] >= count:
            raise AssertionError(f"Turning NGC/IC off left catalog {self.selection[0]} open")

    def save_custom_list(self, text, shown=True):
        """Saves the settings page with only the first custom list filled in, as Clay returns it:
        the name and the text percent-encoded (src/pkjs/list_fields.js). Empty text deletes it.
        """
        import urllib.parse
        encode = lambda value: urllib.parse.quote(value, safe="!()*")
        self.inject_settings_response(
            {"LIST_NAME_1": {"value": encode("Test" if text else "")},
             "LIST_SHOWN_1": {"value": shown}, "LIST_TEXT_1": {"value": encode(text)}},
            f"custom list shown={shown} {text!r}")

    def check_custom_lists(self, objects):
        """A custom list of the settings page (#8): an own object and two references, a restart,
        and the list turned off.

        The platforms without phone catalogs must get nothing.
        """
        count = len(objects)
        supported = self.platform in PHONE_CATALOG_PLATFORMS
        text = "HD 1,Test star,10.5,41.2,6.5,star\nJupiter\nM31\n"
        try:
            self.set_phone_catalogs([])  # a failed earlier run may have left some
            self.save_custom_list("")
            self.capture({"CFG_BANNER": 0})
            self.navigate(0, 0, objects)
            visible = 0
            while visible < count:
                visible += 1
                self.select_quickly(1)
                if self.selection[0] == 0:
                    break
            self.save_custom_list(text)
            self.select_quickly(visible)
            if not supported:
                if self.selection[0] != 0 or "TEST_PERSIST" in self.logs():
                    raise AssertionError(f"A watch without phone catalogs listed one: {self.selection}")
                return
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline and self.selection[0] != count:
                time.sleep(1)
                self.capture()
            if self.selection[0] != count:
                raise AssertionError(f"Select did not open the custom list: {self.selection}")
            found = []
            for _ in range(3):
                screen, (catalog, obj, _), _ = self.capture()
                found.append((catalog, obj, screen[3]))  # the object label, the ID here
                self.run("emu-button", "click", "down")
            if found != [(count, 0, "HD 1"), (count, 1, "Jupiter"), (count, 2, "M31")]:
                raise AssertionError(f"Wrong custom list objects: {found}")
            _, (_, obj, _), _ = self.capture()
            if obj != 0:
                raise AssertionError(f"The custom list holds more than 3 objects: {obj}")
            self.screenshot(self.output / "custom-list.png")
            self.set_app_running(False)
            self.set_app_running(True)
            time.sleep(1)
            self.capture()
            if self.selection[0] != count or self.persist_writes() != 0:
                raise AssertionError("The custom list did not survive a restart without writes: "
                                     f"{self.selection}, {self.persist_writes()} writes")
            self.save_custom_list(text, shown=False)
            self.capture()
            if self.selection[0] >= count:
                raise AssertionError(f"Hiding the list left catalog {self.selection[0]} open")
        finally:
            self.save_custom_list("")
            self.capture(BASE_SETTINGS)

    def favorites_state(self):
        """(persist writes since launch, shown count) from the latest TEST_FAVORITES line."""
        found = re.findall(r"TEST_FAVORITES \d+ (\d+) (\d+)", self.logs())
        if not found:
            raise AssertionError("No TEST_FAVORITES line in the app log")
        return int(found[-1][0]), int(found[-1][1])

    def wait_favorites(self, shown, label=None, writes=None, timeout=30):
        """Captures until Favorites holds `shown` entries (and shows `label`, and has made at
        least `writes` cache writes): the phone answers asynchronously."""
        deadline = time.monotonic() + timeout
        while True:
            screen, _, _ = self.capture()
            state = self.favorites_state()
            if (state[1] == shown and (label is None or screen[3] == label) and
                    (writes is None or state[0] >= writes)):
                return state
            if time.monotonic() >= deadline:
                raise AssertionError(
                    f"Favorites: {state[1]} entries, {state[0]} writes, label {screen[3]!r}; "
                    f"expected {shown} entries, label {label!r}, writes >= {writes}")
            time.sleep(1)

    def select_until(self, catalog, limit):
        """Select (faster than the catalog hold time) until `catalog` is on screen."""
        for _ in range(limit):
            if self.selection[0] == catalog:
                return
            self.select_quickly(1)
        if self.selection[0] != catalog:
            raise AssertionError(f"Select did not reach catalog {catalog}: {self.selection}")

    def long_up(self):
        """Hold Up and capture while it is held: returns the banner message.

        The button stays down until the long-press notice has been seen. A fixed hold
        (the app's threshold is 700 ms) is flaky on a loaded emulator: if the long-click
        timer fires late the release arrives first and the app treats it as a short press.
        """
        before = self.selection
        actions = [("press", "up"), ("wait", 0.85)]
        for _ in range(4):
            actions += [("capture",), ("wait", 0.25)]
        actions.append(("release",))
        captures = self.quick_interactions(actions)
        # Judge the capture that shows the notice; later ones may be after it closed.
        seen = next((c for c in captures if c[4] is not None), None)
        if seen is None:
            if self.selection != before:
                raise AssertionError(
                    f"Hold Up was not seen as a long press: the selection moved {before} -> {self.selection}")
            return None
        self.selection = tuple(seen[1][:2])
        self.details = seen[3]
        self.banner_message = seen[4]
        if self.selection != before:
            raise AssertionError(f"Hold Up moved the selection: {before} -> {self.selection}")
        return seen[4]

    def long_press_screenshot(self, button, image, scale=2):
        """Holds `button` for a long press and screenshots while the notice is up.

        The notice is up for one second, less than a separate `pebble screenshot` takes to
        start, so this grabs the screen inside the REPL session that holds the button.
        """
        script = f"""def hold():
    import time
    import png
    from argparse import Namespace
    from pebble_tool.commands.emucontrol import send_data_to_qemu
    from pebble_tool.commands.screenshot import ScreenshotCommand
    from libpebble2.communication.transports.qemu.protocol import QemuButton
    buttons = {{"up": QemuButton.Button.Up, "down": QemuButton.Button.Down,
               "select": QemuButton.Button.Select, "back": QemuButton.Button.Back}}
    command = ScreenshotCommand()
    command.pebble = pebble
    try:
        send_data_to_qemu(pebble.transport, QemuButton(state=buttons[{button!r}]))
        time.sleep(1.0)
        picture = command._grab_processed_image(Namespace(no_correction=False, scale={scale}),
                                                show_progress=False)
    finally:
        send_data_to_qemu(pebble.transport, QemuButton(state=0))
    png.from_array(picture, mode="RGBA;8").save({str(image)!r})
    print("TEST_HELD_SCREENSHOT_SAVED", flush=True)

hold()
"""
        args = self.args("repl")
        self.commands.write(" ".join(args) + f" # held {button} screenshot\n")
        self.commands.flush()
        result = subprocess.run(args, input=script, cwd=ROOT, env=self.env, text=True,
                                capture_output=True, timeout=60)
        self.commands.write(result.stdout + result.stderr)
        self.commands.flush()
        if result.returncode or "TEST_HELD_SCREENSHOT_SAVED" not in result.stdout:
            raise RuntimeError(f"Held-button screenshot failed; see {self.output / 'commands.log'}")
        time.sleep(0.5)
        self.capture()

    def check_favorites(self, objects):
        """Favorites catalog (#7): empty state, long-press Up, phone sync, persistence, offline."""
        ids = catalog_ids()
        registry = json.loads((ROOT / "catalogs/catalogs.json").read_text())["catalogs"]
        if registry[-1] != "favorites.csv":
            raise AssertionError("Favorites is not the last catalog")
        count, fav = len(objects), len(objects) - 1
        rows = {"sol": objects[0][2], "messier": objects[2][30], "other": objects[2][41],
                "offline": objects[0][4]}
        position = {"sol": (0, 2), "messier": (2, 30), "other": (2, 41), "offline": (0, 4)}
        refs = {"sol": [ids[0], rows["sol"]["id"]], "messier": [ids[2], rows["messier"]["id"]],
                "other": [ids[2], rows["other"]["id"]], "offline": [ids[0], rows["offline"]["id"]]}
        label = {key: row["name"] or row["id"] for key, row in rows.items()}
        settings = {**BASE_SETTINGS, "CFG_LABEL_MODE": 1}  # the label is the object's name
        shots = os.environ.get("PUSHTO_TEST_SHOTS")  # keep screenshots here, for people to look at

        def shot(name):
            if shots:
                Path(shots).mkdir(parents=True, exist_ok=True)
                self.screenshot(Path(shots) / f"{self.platform}-{name}.png", scale=2)

        def restart():
            self.set_app_running(False)
            self.set_app_running(True)
            time.sleep(1)
            # The restarted phone side sends its own settings again (and is no longer muted).
            self.capture(settings)

        def exit_app():
            self.quick_interactions([("click", "back", 0.1), ("wait", 1.0), ("assert-stopped",)])
            self.set_app_running(True)
            time.sleep(1)
            self.capture(settings)

        def entries(n):
            """Labels of the next `n` entries, moving down from the one shown."""
            labels = []
            for _ in range(n):
                # A step to an uncached Solar System object shows the `...` loading banner,
                # which hides the label (a step takes about a second on a 64 KB platform):
                # capture again until it has cleared.
                deadline = time.monotonic() + 15
                screen = self.capture()[0]
                while screen[0] != "0" and time.monotonic() < deadline:
                    time.sleep(0.5)
                    screen = self.capture()[0]
                labels.append(screen[3])
                self.quick_interactions([("click", "down", 0.1)])
            return labels

        def open_favorites():
            self.select_until(fav, count)

        def reopen_favorites():
            self.select_quickly(1)
            if self.selection[0] != 0:
                raise AssertionError("Select after Favorites did not wrap to the first catalog")
            open_favorites()

        def add(key, expect="Added to Favorites"):
            self.navigate(*position[key], objects)
            if shots and key == "sol":
                # The notice is checked on the other adds; this one is screenshotted.
                Path(shots).mkdir(parents=True, exist_ok=True)
                self.long_press_screenshot("up", Path(shots) / f"{self.platform}-banner.png")
                banner = expect
            else:
                banner = self.long_up()
            if banner != expect:
                raise AssertionError(f"Expected the {expect!r} banner, got {banner!r}")
            time.sleep(1.5)  # the notice closes; long-press is ignored while one is up

        def clear_favorites():
            """Leaves the watch and the phone with no favorites, whatever an earlier run left.

            The watch keeps its list and any unconfirmed change in persist storage (keys 14-16),
            which `pebble wipe` would clear but a reused emulator keeps. A restart with the phone
            answering sends the unconfirmed changes; emptying the phone's list again and opening
            Favorites then gives the watch an empty list, which empties its cache.
            """
            self.set_phone_favorites([])
            self.capture(settings)
            restart()
            time.sleep(2)  # the phone answers the changes the watch sends after JS_READY
            self.set_phone_favorites([])
            open_favorites()
            self.wait_favorites(0)
            self.select_quickly(1)
            if self.selection[0] != 0:
                raise AssertionError("Select after Favorites did not wrap to the first catalog")

        try:
            clear_favorites()
            restart()
            # 1. Empty Favorites shows its title and the hint, and a long-press does nothing.
            open_favorites()
            self.wait_favorites(0)
            shot("empty")
            if self.details[7] not in ("Hold Up to add objects", "Hold Up to add"):
                raise AssertionError(f"Empty Favorites hint missing: {self.details[7]!r}")
            if shots:
                Path(shots).mkdir(parents=True, exist_ok=True)
                self.long_press_screenshot("up", Path(shots) / f"{self.platform}-empty-hint.png")
                hint = "Hold Up on a selected catalog object to add"
            else:
                hint = self.long_up()
            if hint != "Hold Up on a selected catalog object to add":
                raise AssertionError(f"Hold Up on empty Favorites showed {hint!r}")
            time.sleep(1.5)  # the notice closes
            self.select_quickly(1)
            if self.selection[0] != 0:
                raise AssertionError("Select after Favorites did not wrap to the first catalog")
            # 2/3. Add a Solar System and a Messier object; the phone answers each: no writes.
            restart()
            if self.favorites_state()[0] != 0:
                raise AssertionError("Restart wrote to the favorites cache")
            add("sol")
            add("messier")
            self.capture()
            if self.favorites_state() != (0, 2):
                raise AssertionError(f"After two adds (writes, shown) = {self.favorites_state()}, "
                                     "expected (0, 2): the phone's answers must not write")
            # Opening Favorites asks the phone: its list differs from the cache, one write.
            open_favorites()
            self.wait_favorites(2, label["sol"], writes=1)
            shot("object")
            self.quick_interactions([("click", "down", 0.1), ("capture",)])
            self.wait_favorites(2, label["messier"], writes=1)
            # Leaving and opening again: the same list, no more writes.
            # (Favorites reopens on the object it showed last.)
            reopen_favorites()
            time.sleep(3)
            self.wait_favorites(2, label["messier"])
            if self.favorites_state() != (1, 2):
                raise AssertionError(f"Reopening Favorites: (writes, shown) = "
                                     f"{self.favorites_state()}, expected (1, 2)")
            # 4. Remove from inside Favorites: it stays on screen until the user moves.
            if self.long_up() != "Removed from Favorites":
                raise AssertionError("Expected the Removed from Favorites banner")
            time.sleep(1.5)
            self.wait_favorites(1, label["messier"])
            if self.selection != (fav, 1):
                raise AssertionError(f"The removed favorite left the screen: {self.selection}")
            self.quick_interactions([("click", "down", 0.1), ("capture",)])
            self.wait_favorites(1, label["sol"])
            # The phone's answer reaches the cache when Favorites is opened again.
            reopen_favorites()
            self.wait_favorites(1, label["sol"], writes=2)
            # 5. The cache survives a restart: with the phone muted, only the cache can answer.
            self.select_quickly(1)
            restart()
            self.set_phone_favorites([refs["sol"]], mute=True)
            self.capture()
            open_favorites()
            time.sleep(3)
            self.wait_favorites(1, label["sol"])
            if self.favorites_state()[0] != 0:
                raise AssertionError("Opening Favorites with no phone wrote the cache")
            # 6. Clay-side edit: another object; it shows when Favorites is opened again.
            self.set_phone_favorites([refs["other"]])
            reopen_favorites()
            # The shown favorite that left the list stays until the user moves.
            self.wait_favorites(1, label["sol"], writes=1)
            self.quick_interactions([("click", "down", 0.1), ("capture",)])
            self.wait_favorites(1, label["other"])
            # 7. Offline: the phone ignores the change; it is kept and sent after the restart.
            self.set_phone_favorites([refs["other"]], mute=True)
            self.select_quickly(1)
            self.select_until(0, count)
            add("offline")
            exit_app()  # Back: the unconfirmed change is written once at exit
            self.capture()
            open_favorites()
            self.wait_favorites(2, writes=1)
            order = entries(2)
            if order != [label["other"], label["offline"]] and \
                    order != [label["offline"], label["other"]]:
                raise AssertionError(f"Favorites holds {order}, expected the phone's list "
                                     f"{label['other']} and the offline add {label['offline']}")
            # 8. A hidden Favorites is skipped by Select; its entries stay.
            ids_hidden = hidden_list(ids[fav])
            self.capture({**settings, "CFG_HIDDEN_CATALOGS": ids_hidden})
            if self.selection[0] != fav:
                raise AssertionError("Hiding the active catalog moved the selection")
            visited = [c[1][0] for c in self.quick_interactions(
                [a for _ in range(count - 1) for a in (("click", "select", 0.1), ("capture",))])]
            if visited != list(range(count - 1)):
                raise AssertionError(f"Select visited {visited} with Favorites hidden")
            self.capture(settings)
            open_favorites()
            self.wait_favorites(2)
            if sorted(entries(2)) != sorted([label["other"], label["offline"]]):
                raise AssertionError("Showing Favorites again lost entries")
        finally:
            try:
                # Leave nothing behind for a later case or run on the same emulator.
                clear_favorites()
            except Exception as error:  # keep the case's own failure, if any
                print(f"{self.platform}: Favorites cleanup failed: {error}", flush=True)
                self.set_phone_favorites([])
            self.capture(BASE_SETTINGS)

    def satellite_omms(self, now, age_hours=6.0):
        """ISS and Hubble OMM objects from the phone fixtures with the epoch `age_hours` before
        `now` (the app's clock, UTC seconds), nudged by a different amount each run so that their
        elements blob differs from any copy an earlier run left on the watch.

        Only the epoch moves, so the orbit is no real orbit of the satellite; the case checks what
        the watch shows, not where the satellite is (the host tests compare positions)."""
        fixtures = ROOT / "test" / "pkjs" / "fixtures"
        omms = [json.loads((fixtures / name).read_text())[0]
                for name in ("celestrak_iss_2026-12-12.json", "celestrak_hst_2026-12-12.json")]
        nudge = (int(time.time()) % 100000) * 1e-6  # degrees of mean anomaly, below 0.1
        epoch = datetime.datetime.fromtimestamp(now - age_hours * 3600, datetime.timezone.utc)
        for omm in omms:
            omm["MEAN_ANOMALY"] = round(omm["MEAN_ANOMALY"] + nudge, 6)
            omm["EPOCH"] = epoch.strftime("%Y-%m-%dT%H:%M:%S.%f")
        return omms

    def geosynchronous_omm(self, now, longitude_deg=KITT_PEAK["LOC_LON_E6"] / 1e6):
        """A geosynchronous satellite (NORAD 43700, 1.0027 rev/day, inclination 0.05 degrees) over
        `longitude_deg` (east, Kitt Peak's by default) at the ISS fixture's epoch, so it is high in
        the sky there: the phone sends full elements (VALID and DEEP_SPACE) and the watch shows a
        position and the "Geosynchronous" footer."""
        # Named to sort before "ISS" (the phone sorts by name), so the ISS keeps index 1.
        omm = dict(self.satellite_omms(now)[0], NORAD_CAT_ID=43700, OBJECT_NAME="AAA GEO",
                   MEAN_MOTION=1.0027, ECCENTRICITY=0.0003, INCLINATION=0.05,
                   ARG_OF_PERICENTER=0.0)
        epoch = datetime.datetime.strptime(omm["EPOCH"], "%Y-%m-%dT%H:%M:%S.%f").replace(
            tzinfo=datetime.timezone.utc)
        jd = 2440587.5 + epoch.timestamp() / 86400.0
        gmst = (280.46061837 + 360.98564736629 * (jd - 2451545.0)) % 360.0  # Meeus 12.4
        # The right ascension of a satellite at the equator is its longitude plus GMST; the mean
        # anomaly keeps the small nudge that satellite_omms gave it.
        omm["RA_OF_ASC_NODE"] = round((longitude_deg + gmst - omm["MEAN_ANOMALY"]) % 360.0, 6)
        return omm

    def app_now(self):
        """The app's clock in UTC seconds, from a capture."""
        return self.capture()[1][2]

    def satellite_view(self, timeout=40, reason=None, positioned=False):
        """Captures the main screen once a second until its reason line is `reason` or (positioned)
        it shows a position; returns the screen groups. The details are in self.details."""
        deadline = time.monotonic() + timeout
        shown = None
        while time.monotonic() < deadline:
            screen, _, _ = self.capture()
            shown = (screen[4], screen[5], self.details[7], self.details[2])
            if positioned and not screen[4].startswith("---") and not screen[5].startswith("---"):
                return screen
            if reason is not None and self.details[7] == reason:
                return screen
            time.sleep(1)
        raise AssertionError(f"{self.platform}: the satellite screen never reached "
                             f"{'a position' if positioned else repr(reason)}; last: {shown}")

    def check_no_position(self, screen, reason):
        """`---.-°` and the reason; the warning icon (round screens show only the icon)."""
        if not (screen[4].startswith("---") and screen[5].startswith("---")):
            raise AssertionError(f"Expected placeholders for '{reason}', got {screen[4]!r} {screen[5]!r}")
        if self.details[7] != reason or self.details[2] != "4":
            raise AssertionError(f"Expected reason {reason!r} with the warning icon, got "
                                 f"{self.details[7]!r}, icon {self.details[2]}")

    def check_position(self, screen):
        parse_angles((screen[4], screen[5]), False)
        # (A location warning may still show its icon, but never a reason.)
        if self.details[7]:
            raise AssertionError(f"A satellite position with a reason: {self.details}")

    def reopen_satellites(self, objects, index=0):
        """After the phone changed the satellite list: cycle around to the Satellites catalog
        again; its blob 0 is stale, so the watch fetches it (after the hold time), forgets the
        saved object and opens it at the catalog's default object `index` (the ISS when listed,
        else the first satellite)."""
        sat = len(objects)
        self.select_quickly(sat + 1)
        deadline = time.monotonic() + 40
        while time.monotonic() < deadline:
            time.sleep(1)
            _, (catalog, obj, _), _ = self.capture()
            if catalog == sat and obj == index:
                break
        time.sleep(2)
        _, (catalog, obj, _), _ = self.capture()
        if (catalog, obj) != (sat, index):
            raise AssertionError(f"The Satellites catalog did not reopen at {index}: {(catalog, obj)}")

    def satellite_object_change(self):
        """Down then up: the same satellite again, read afresh from the catalog (a new request
        for elements after the hold time, if they are due)."""
        self.quick_interactions([("click", "down", 0.1), ("wait", 0.4), ("click", "up", 0.1)])

    def satellite_requests(self):
        return len(re.findall(r"SAT req 2\b", self.logs()))

    def check_satellite_elements(self, objects):
        """Satellites (#106, #107): off by default, blob 1 only on demand, positions, the states.

        The phone cannot reach CelesTrak from the emulator, so it seeds its cache from OMM objects
        (test hook). Every state is read from the TEST_SCREEN/TEST_DETAIL/TEST_PREVIEW lines, so
        release and debug builds run the same checks; the debug build also logs `SAT req 2` when it
        asks the phone for the elements and a `SAT <norad> age= req= el= az=` line. Other
        platforms hold no satellites: nothing is sent and Select cycles built-ins.
        """
        count = len(objects)
        sat = count
        debug = self.uuid == DEBUG_UUID
        try:
            self.set_satellites([])  # a failed earlier run may have left them on
            self.capture({"CFG_BANNER": 0})
            self.navigate(0, 0, objects)
            visible = 0
            while visible < count:
                visible += 1
                self.select_quickly(1)
                if self.selection[0] == 0:
                    break
            omms = self.satellite_omms(self.app_now())
            if self.platform not in SATELLITE_PLATFORMS:
                # The phone sends no directory and the cycle is unchanged.
                self.set_satellites(omms)
                self.select_quickly(visible)
                if self.selection[0] != 0 or "TEST_PERSIST" in self.logs():
                    raise AssertionError("A watch without satellites listed a catalog: "
                                         f"{self.selection}")
                return
            # (a) Off by default: no Satellites catalog, nothing fetched from CelesTrak.
            self.select_quickly(visible)
            if self.selection[0] != 0 or max(self.visited) >= count:
                raise AssertionError(f"Satellites are off but Select visited {self.visited}")
            log = self.logs()
            if "phone companion ready" not in log:
                raise AssertionError("The phone side log is missing; cannot check for requests")
            if re.search(r"celestrak|SAT ", log, re.IGNORECASE):
                raise AssertionError("Satellites are off but the log mentions CelesTrak or SAT")
            # The phone has the satellites but no elements for them yet: the catalog opens
            # (blob 0 only) and the watch has nothing to request. NORAD numbers no earlier run
            # used, so that no copy of elements left on the watch matches them.
            self.set_satellites([99001, 99002])
            self.capture(BASE_SETTINGS)  # the catalog is hidden by default; show every catalog
            written = self.persist_writes()
            # (b) Cycling past the catalog within the hold time loads nothing and requests nothing.
            captures = self.quick_interactions(
                [action for _ in range(visible + 1) for action in (("click", "select", 0.1), ("capture",))])
            self.selection = tuple(captures[-1][1][:2])
            # The click that reaches the catalog opens it (cached) or shows the loading banner.
            if self.selection[0] != 0 or not any(
                    capture[1][0] == sat or "Load" in (capture[4] or "") for capture in captures):
                raise AssertionError("Select did not pass the Satellites catalog: "
                                     f"{[(c[1][0], c[4]) for c in captures]}")
            time.sleep(2)
            self.capture()
            if self.persist_writes() != written or self.satellite_requests():
                raise AssertionError("Passing the Satellites catalog wrote to the cache or "
                                     f"requested elements: {self.persist_writes()} writes, "
                                     f"{self.satellite_requests()} requests")
            self.select_quickly(visible)
            deadline = time.monotonic() + 20
            while time.monotonic() < deadline and (self.selection[0] != sat or not self.persist_writes()):
                time.sleep(1)
                self.capture()
            time.sleep(2.5)
            screen, (catalog, obj, _), _ = self.capture()
            if (catalog, obj) != (sat, 0):
                raise AssertionError(f"The Satellites catalog did not open at its first satellite: {(catalog, obj)}")
            if self.satellite_requests():
                raise AssertionError("Elements were requested although the phone has none")
            # (a2) Missing elements, no request in flight: `---.-°` and the reason (an icon only on
            # round screens, where the reason is not drawn but still in the screen state).
            self.check_no_position(screen, "Elements need refresh")
            self.run("screenshot", "--scale", 1, "--no-open", self.output / "satellite-needed.png")
            # (a3) The selection banner says so in place of the AZ/ALT preview.
            self.capture({"CFG_BANNER": 1})
            captures = self.quick_interactions([("click", "down", 0.1), ("capture",)])
            preview = re.search(rf"TEST_PREVIEW {self.sequence} ([^\r\n]*)", self.logs())
            if captures[0][0][0] != "1" or not preview or preview.group(1) != "Elements need refresh":
                raise AssertionError("Banner preview of a satellite without elements: "
                                     f"banner {captures[0][0][0]}, {preview and preview.group(1)!r}")
            self.run("screenshot", "--scale", 1, "--no-open", self.output / "satellite-banner.png")
            self.capture({"CFG_BANNER": 0})
            self.quick_interactions([("wait", 1.6), ("click", "up", 0.1)])
            if self.satellite_requests():
                raise AssertionError("Elements were requested although the phone has none")
            written = self.persist_writes()

            # (b2) Elements 10 days old, delivered while the phone answers: the watch asks once the
            # satellite stayed selected, gets them and refuses a position: `---.-°`, "Elements too
            # old". The catalog is sorted by name (Hubble, ISS) and opens at its default object,
            # the ISS (index 1), after the list change.
            now = self.app_now()
            old = self.satellite_omms(now, age_hours=240.0)
            self.set_satellites(old)
            self.reopen_satellites(objects, index=1)
            screen = self.satellite_view(reason="Elements need refresh", timeout=60)
            self.check_no_position(screen, "Elements need refresh")
            self.run("screenshot", "--scale", 1, "--no-open", self.output / "satellite-too-old.png")
            # Favorites holds built-in objects only: long-press Up on a satellite says so.
            banner = self.long_up()
            if banner != "Satellites not supported in Favorites":
                raise AssertionError(f"Expected the satellite Favorites banner, got {banner!r}")
            if debug and not re.search(r"SAT 25544 age=24\d\.\dh req=[01] el=- az=-", self.logs()):
                raise AssertionError("No SAT line without a position for the too old elements")
            # (e) The phone is out of reach and has newer elements: the request ends by timeout,
            # nothing is written and the old elements keep giving `---.-°`. While it waits the
            # screen says "Loading elements".
            fresh = self.satellite_omms(self.app_now())
            mark = len(self.logs())
            writes = self.persist_writes()
            self.set_satellites(fresh, mute=True)
            screen = self.satellite_view(reason="Loading elements", timeout=30)
            self.check_no_position(screen, "Loading elements")
            self.run("screenshot", "--scale", 1, "--no-open", self.output / "satellite-loading.png")
            screen = self.satellite_view(reason="Elements need refresh", timeout=40)
            self.check_no_position(screen, "Elements need refresh")
            segment = self.logs()[mark:]
            if debug and segment.count("SAT req 2") != 1:
                raise AssertionError(f"Expected one blob 1 request, got {segment.count('SAT req 2')}")
            # The new directory entry is written; the request that gets no answer writes no blob.
            if debug and "Cache write" in segment.split("SAT req 2", 1)[1]:
                raise AssertionError("A muted phone left elements or writes after the request")
            # (c) The phone answers again. Staying on a satellite for the hold time requests the
            # elements once; they arrive and the position appears (a debug build logs it too).
            mark = len(self.logs())
            self.set_satellites(fresh)
            self.satellite_object_change()
            screen = self.satellite_view(reason=None, positioned=True, timeout=60)
            self.check_position(screen)
            self.run("screenshot", "--scale", 1, "--no-open", self.output / "satellite.png")
            if debug:
                lines = SAT_LINE.findall(self.logs()[mark:])
                if not lines:
                    raise AssertionError("No SAT line after the elements should have arrived")
                norad, age, requested, elevation, azimuth = lines[-1]
                if (norad != "25544" or requested != "1" or not -90 <= float(elevation) <= 90 or
                        not 0 <= float(azimuth) < 360):
                    raise AssertionError(f"Implausible SAT line: {lines[-1]}")
                print(f"{self.platform}: SAT req 2 x1, SAT {' '.join(lines[-1][:1])} age={age}h "
                      f"req={requested} el={elevation} az={azimuth}", flush=True)
                if self.logs()[mark:].count("SAT req 2") != 1:
                    raise AssertionError("Expected exactly one blob 1 request after the phone "
                                         f"answered again, got {self.logs()[mark:].count('SAT req 2')}")
            time.sleep(3)
            self.capture()
            written = self.persist_writes()
            if not written:
                raise AssertionError("The elements were not written to the cache")
            # The position moves: a satellite is calculated at every refresh, never cached.
            first = self.capture()[0]
            time.sleep(3)
            second = self.capture()[0]
            if first[4:6] == second[4:6]:
                raise AssertionError(f"A satellite position did not change in 3 s: {first[4:6]}")
            # (e) The next-pass footer replaces the rise/set line (#107b); it follows "Show rise/set".
            self.check_satellite_passes(debug)
            # (f) A geosynchronous satellite over Kitt Peak, listed with the ISS so that the blob
            # that holds it arrives while the ISS is current (index 1 in both lists): it has a
            # position like any satellite, and its footer says "Geosynchronous" in place of a pass
            # countdown (#125). Nothing is requested or written once it is shown.
            self.capture({**KITT_PEAK, "LOC_TIME": self.app_now(), "CFG_SHOW_EVENT": 1})
            geo = self.geosynchronous_omm(self.app_now())
            iss_again = self.satellite_omms(self.app_now())[0]
            mark = len(self.logs())
            self.set_satellites([iss_again, geo])
            self.satellite_view(positioned=True, timeout=60)
            time.sleep(10)  # the new list makes blob 1 due: it is requested while the ISS is current
            self.capture()
            if debug and self.logs()[mark:].count("SAT req 2") != 1:
                raise AssertionError("Expected one blob 1 request for the new list, got "
                                     f"{self.logs()[mark:].count('SAT req 2')}")
            self.reopen_satellites(objects, index=1)  # blob 0 has the new list: at the ISS
            self.quick_interactions([("click", "up", 0.1)])  # the geosynchronous one, index 0
            mark = len(self.logs())
            screen = self.satellite_view(positioned=True, timeout=30)
            self.check_position(screen)
            self.wait_footer(r"Geosynchronous$", timeout=60)
            elevation = parse_angles((screen[4], screen[5]), False)[1]
            if not 40 < elevation < 80:
                raise AssertionError(f"A geosynchronous satellite over the site is at {elevation} degrees")
            self.run("screenshot", "--scale", 1, "--no-open", self.output / "satellite-geosynchronous.png")
            if debug:
                searches = self.pass_searches(mark)
                if not searches or searches[-1][0] != 5:  # ASTRO_PASS_GEOSYNCHRONOUS
                    raise AssertionError(f"Expected a geosynchronous search result: {searches}")
                print(f"{self.platform}: GEO search {PASS_LOG.findall(self.logs()[mark:])[-1]}", flush=True)
            mark, written = len(self.logs()), self.persist_writes()
            time.sleep(5)
            screen = self.capture()[0]
            self.check_position(screen)
            if self.details[5] != "Geosynchronous":
                raise AssertionError(f"Geosynchronous footer: {self.details[5]!r}")
            if self.persist_writes() != written or (debug and self.logs()[mark:].count("SAT req 2")):
                raise AssertionError("A geosynchronous satellite caused a request or cache writes")
            self.quick_interactions([("click", "down", 0.1)])
            self.satellite_view(positioned=True, timeout=30)
            # (g) Holding Down on a satellite also asks the phone to refresh its elements (#131),
            # fresh or not; the elements blob is unchanged, so no transfer follows.
            if debug:
                mark = len(self.logs())
                self.quick_interactions([("wait", 8), ("click", "down", 1.2), ("wait", 2)])
                held = self.logs()[mark:].count("SAT hold refresh 4")
                if held != 1:
                    raise AssertionError(f"Expected one refresh request on hold Down, got {held}")
                if self.logs()[mark:].count("SAT req 2"):
                    raise AssertionError("A refresh request started a blob 1 transfer")
                self.satellite_view(positioned=True, timeout=30)
            # (d) After an app restart the elements are there with no new request or write.
            requests, shown = self.satellite_requests(), len(SAT_LINE.findall(self.logs()))
            self.set_app_running(False)
            self.set_app_running(True)
            time.sleep(1)
            self.capture()
            screen = self.satellite_view(positioned=True, timeout=30)
            self.check_position(screen)
            if debug:
                deadline = time.monotonic() + 15
                while time.monotonic() < deadline and len(SAT_LINE.findall(self.logs())) == shown:
                    time.sleep(1)
                lines = SAT_LINE.findall(self.logs())
                if len(lines) == shown or lines[-1][0] != "25544" or lines[-1][2] != "0":
                    raise AssertionError(f"No SAT line without a request after the restart: {lines[shown:]}")
                print(f"{self.platform}: after restart SAT {lines[-1][0]} age={lines[-1][1]}h "
                      f"req={lines[-1][2]} el={lines[-1][3]} az={lines[-1][4]}", flush=True)
            time.sleep(3)
            self.capture()
            if (self.selection[0] != sat or self.satellite_requests() != requests or
                    self.persist_writes() != 0):
                raise AssertionError("Restart requested or wrote elements: "
                                     f"{self.selection}, {self.satellite_requests() - requests} "
                                     f"requests, {self.persist_writes()} writes")
        finally:
            self.set_satellites([])
            self.capture(BASE_SETTINGS)
        if self.selection[0] >= count:
            raise AssertionError(f"Turning satellites off left catalog {self.selection[0]} open")

    def wait_footer(self, pattern, timeout=90, location=None):
        """Captures once a second until the event field (the footer) matches `pattern`; returns it."""
        deadline = time.monotonic() + timeout
        shown = None
        while time.monotonic() < deadline:
            self.capture(location)
            location = None
            shown = self.details[5]
            if re.match(pattern, shown):
                return shown
            time.sleep(1)
        raise AssertionError(f"{self.platform}: the footer never matched {pattern!r}; last: {shown!r}")

    def pass_searches(self, mark):
        """The debug log's finished searches after `mark`: (kind, aos, los, window) tuples."""
        return [(int(m[1]), int(m[5]), int(m[6]), int(m[7])) for m in PASS_LOG.finditer(self.logs()[mark:])]

    def pass_peak(self, mark):
        """The newest finished search after `mark` (debug): (peak UTC seconds, maximum elevation in
        hundredths of a degree), or (0, -1) when the peak of the pass under way is behind."""
        last = list(PEAK_LOG.finditer(self.logs()[mark:]))[-1]
        return int(last[1]), int(last[2])

    def check_pass_max(self, mark=None):
        """The footer's right side of the capture just taken (the "NN°" the window labels "Peak
        elevation" or "Peak EL"): empty without a countdown or clock time, else the whole-degree
        maximum of the pass (debug: as logged; the footer is absent
        only when the peak of a pass under way is behind, which the log says as max -1)."""
        text, shown = self.details[5], self.details[6]
        if not (PASS_COUNTDOWN.match(text) or PASS_CLOCK.match(text)):
            if shown:
                raise AssertionError(f"{text!r} has the right-hand text {shown!r}")
            return
        match = PASS_MAX.match(shown)
        logged = self.pass_peak(mark)[1] if mark is not None else None
        if logged == -1 or (not match and text.startswith("LOS")):
            if shown:
                raise AssertionError(f"{text!r} shows {shown!r} with the peak behind")
            return
        if not match or int(match[1]) > 90:
            raise AssertionError(f"{text!r} has no maximum elevation on the right: {shown!r}")
        if logged is not None and abs(int(match[1]) - logged / 100) > 0.51:
            raise AssertionError(f"The footer shows {shown!r}, the search logged {logged / 100}")

    def set_clock(self, timestamp):
        self.run("emu-set-time", "--utc", timestamp)
        time.sleep(1)

    def pass_footer_after(self, mark, timeout=60):
        """After a clock or location change (debug): the newest finished search and the footer, once
        the footer follows it. Returns (kind, aos, los, window, text, app clock)."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            searches = self.pass_searches(mark)
            if searches:
                time.sleep(1.5)  # a repeat of the search may follow the first one
                _, (_, _, now), _ = self.capture()
                return (*self.pass_searches(mark)[-1], self.details[5], now)
            time.sleep(1)
        raise AssertionError(f"{self.platform}: no pass search finished after the change")

    def check_countdown(self, text, target, now, label, tolerance=4):
        """`text` counts down to `target` (UTC seconds) as of `now`, within the tolerance."""
        match = PASS_COUNTDOWN.match(text)
        if not match or match[1] != label:
            raise AssertionError(f"Expected a {label} countdown, got {text!r}")
        shown = int(match[2]) * 60 + int(match[3]) if match[2] else int(match[4]) * 3600 + int(match[5]) * 60
        if abs(shown - (target - now)) > tolerance + (60 if match[4] else 0):
            raise AssertionError(f"{text!r} is not {target - now} s from now ({now})")

    def wait_log_after(self, mark, pattern, timeout):
        """Waits for `pattern` in the log written after `mark`; returns the match."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            match = re.search(pattern, self.logs()[mark:])
            if match:
                return match
            time.sleep(0.25)
        raise AssertionError(f"{self.platform}: no log line {pattern!r} within {timeout} s")

    def check_pass_alerts(self, aos):
        """Pass alerts (debug build, DESIGN section 7.12): the vibrations at 300, 60 and 0 s before
        the AOS of the shown satellite, each on a real crossing of the running clock only."""
        def alerts(mark):
            return [m[0] for m in re.finditer(PASS_ALERT_LOG, self.logs()[mark:])]

        # A clock set inside the window is no crossing: no catch-up for the 300 s alert.
        mark = len(self.logs())
        self.set_clock(aos - 200)
        time.sleep(3)
        if alerts(mark):
            raise AssertionError(f"A clock jump inside the window alerted: {alerts(mark)}")
        # The setting off: the crossing is seen and skipped, with no vibration.
        self.capture({"CFG_PASS_ALERTS": 0})
        mark = len(self.logs())
        self.set_clock(aos - 70)
        self.wait_log_after(mark, r"Pass alert 60 s skipped: setting off", 25)
        if re.search(r"Pass alert: ", self.logs()[mark:]):
            raise AssertionError("A pass alert vibrated with the setting off")
        self.capture({"CFG_PASS_ALERTS": 1})
        # Each threshold in turn, a few seconds after the clock is set short of it.
        for lead, expected in ((310, 300), (65, 60), (5, 0)):
            mark = len(self.logs())
            self.set_clock(aos - lead)
            self.wait_log_after(mark, rf"Pass alert: {expected} s", 25)
            found = alerts(mark)
            if found != [f"Pass alert: {expected} s"]:
                raise AssertionError(f"Expected only the {expected} s alert, got {found}")
        print(f"{self.platform}: pass alerts at 300, 60 and 0 s, none on a jump or with the "
              "setting off", flush=True)

    def check_peak_alerts(self, peak):
        """The peak alert (debug build, DESIGN section 7.12): a vibration when the running clock
        crosses the peak of the shown pass, not on a jump over it, and once."""
        def alerts(mark):
            return [m[0] for m in re.finditer(PASS_ALERT_LOG, self.logs()[mark:])]

        # The peak: a jump to just before it and on past it alerts nothing (no crossing seen).
        mark = len(self.logs())
        self.set_clock(peak - 100)
        time.sleep(3)
        self.set_clock(peak + 60)
        time.sleep(3)
        if alerts(mark):
            raise AssertionError(f"A clock jump over the peak alerted: {alerts(mark)}")
        # The crossing of the running clock vibrates, once. (The setting off, which skips it, is
        # the AOS alerts' branch; a skipped crossing would also use up this pass's peak alert.)
        mark = len(self.logs())
        self.set_clock(peak - 6)
        self.wait_log_after(mark, r"Pass alert: peak", 25)
        time.sleep(3)
        if alerts(mark) != ["Pass alert: peak"]:
            raise AssertionError(f"Expected only the peak alert, got {alerts(mark)}")
        print(f"{self.platform}: peak alert once, none on a jump", flush=True)

    def check_satellite_passes(self, debug):
        """The satellite footer (#107b): AOS and LOS countdowns, the clock forms, "No pass" and
        "Never rises", with the setting off and on, in the 24 and 12 hour styles.

        Release builds read the footer (the event field) only: whatever the sky holds at the test
        time, it must be one of the forms. The debug build also logs each finished search, which
        gives the pass times; the case then moves the watch's clock to just before an AOS, to the
        pass, and to hours before it, and checks the text against the logged times."""
        def shot(name):
            self.run("screenshot", "--scale", 1, "--no-open", self.output / f"satellite-{name}.png")

        started, clock_at_start = time.monotonic(), self.app_now()
        # Off: no footer text (and no search).
        self.capture({**KITT_PEAK, "LOC_TIME": clock_at_start, "CFG_SHOW_EVENT": 0})
        time.sleep(3)
        self.capture()
        if self.details[5]:
            raise AssertionError(f"A satellite shows a footer with the setting off: {self.details[5]!r}")
        mark = len(self.logs())
        text = self.wait_footer(PASS_TEXT.pattern, location={"CFG_SHOW_EVENT": 1})
        print(f"{self.platform}: satellite footer {text!r} {self.details[6]!r}", flush=True)
        self.check_pass_max(mark if debug else None)
        shot("pass")
        if debug:
            searches = self.pass_searches(mark)
            if not searches:
                raise AssertionError("The footer shows a pass but no search finished")
            if searches[-1][0] not in (0, 2, 3) or not 40 * 3600 < searches[-1][3] <= 48 * 3600:
                raise AssertionError(f"Implausible pass search: {searches[-1]}")
        # Never rises: Hubble cannot reach Greenwich (inclination 28.5 degrees). It is the first
        # satellite of the list; the ISS follows it.
        self.quick_interactions([("click", "up", 0.1)])
        self.capture({**GREENWICH, "LOC_TIME": self.app_now()})
        self.wait_footer(r"Never rises$", timeout=60)
        shot("never-rises")
        # No pass: Hubble climbs to about 50.05 degrees north at most (inclination 28.5 degrees plus
        # the horizon's reach), so at 50.2 it never clears the horizon, and the pre-check (50.3)
        # cannot tell: the search scans all 48 hours.
        mark = len(self.logs())
        self.capture({**NORTH_50_2, "LOC_TIME": self.app_now()})
        self.wait_footer(r"No pass within the next 2 days$", timeout=90)
        shot("no-pass")
        if debug:
            found = [m for m in PASS_LOG.finditer(self.logs()[mark:]) if m[1] == "0"]
            if not found or int(found[-1][2]) < 1000:
                raise AssertionError(f"A full scan was expected: {[m[0] for m in found]}")
            slices = [int(v) for v in re.findall(r"Pass slice: (-?\d+) ms", self.logs()[mark:])]
            print(f"{self.platform}: pass slice times (ms): {slices[:12]}", flush=True)
            print(f"{self.platform}: 48 h search with no pass: {found[-1][2]} evaluations, "
                  f"{found[-1][3]} slices, {found[-1][4]} ms (the emulator clock may jump by whole "
                  "seconds)", flush=True)
        self.capture({**KITT_PEAK, "LOC_TIME": self.app_now()})
        mark = len(self.logs())
        self.quick_interactions([("click", "down", 0.1)])  # the ISS again
        self.wait_footer(PASS_TEXT.pattern, timeout=90)
        self.check_pass_max()
        if not debug:
            self.capture({"CFG_SHOW_EVENT": 0})
            return
        # Debug: time travel to each state, with the log's pass times as the reference.
        try:
            kind, aos, los, window = self.pass_searches(mark)[-1]
            for _ in range(4):
                if kind == 3:
                    break
                mark = len(self.logs())
                self.set_clock(los + 3600 if kind == 2 else self.app_now() + 6 * 3600)
                kind, aos, los, window, text, now = self.pass_footer_after(mark)
            if kind != 3:
                raise AssertionError("No upcoming pass in four tries")
            # The AOS 100 seconds ahead: an m:ss countdown.
            mark = len(self.logs())
            self.set_clock(aos - 100)
            kind, aos, los, window, text, now = self.pass_footer_after(mark)
            if kind != 3:
                raise AssertionError(f"Expected an upcoming pass, search kind {kind}")
            self.check_countdown(text, aos, now, "AOS")
            self.check_pass_max(mark)
            peak, _ = self.pass_peak(mark)
            if not aos < peak < los:
                raise AssertionError(f"The peak {peak} is not between the AOS {aos} and LOS {los}")
            print(f"{self.platform}: pass AOS {aos}, peak {peak} (+{peak - aos} s), LOS {los}, "
                  f"max {self.details[6]!r}", flush=True)
            shot("aos-countdown")
            self.check_pass_alerts(aos)
            # At the AOS the footer switches to the LOS countdown with no new search.
            mark = len(self.logs())
            self.set_clock(aos + 30)
            text = self.wait_footer(r"LOS in ", timeout=30)
            _, (_, _, now), _ = self.capture()
            self.check_countdown(self.details[5], los, now, "LOS")
            self.check_pass_max()  # shown until the LOS (the peak is behind, as the search saw it)
            if not PASS_MAX.match(self.details[6]):
                raise AssertionError(f"The LOS countdown lost the maximum: {self.details[6]!r}")
            if self.pass_searches(mark):
                raise AssertionError(f"The AOS started a new search: {self.pass_searches(mark)}")
            shot("los")
            self.check_peak_alerts(peak)
            # Between one and two hours ahead: an h:mm countdown. An ISS orbit takes about 92
            # minutes, so 90 minutes before the AOS can fall inside the previous pass (the search
            # then says "above"). The previous pass ends at least 80 minutes before this AOS, so
            # just over an hour ahead is clear of it; the other leads are fallbacks.
            for lead in (3700, 4300, 6900):
                mark = len(self.logs())
                self.set_clock(aos - lead)
                kind, a, _, window, text, now = self.pass_footer_after(mark)
                if kind == 3 and 3600 <= a - now <= 7200:
                    break
            else:
                raise AssertionError(f"Expected a pass one to two hours ahead, got {kind}, {a - now} s")
            self.check_countdown(text, a, now, "AOS", tolerance=60)
            if not PASS_COUNTDOWN.match(text) or "h" not in text:
                raise AssertionError(f"Expected an h:mm countdown, got {text!r}")
            self.check_pass_max(mark)
            shot("aos-hours")
            self.run("emu-time-format", "--format", "24h")  # a run cut short may have left 12 h
            # More than two hours ahead: the clock time, with a weekday when it is not today. Another
            # pass may come sooner than `aos`, so move further back until the next AOS is 2 h away.
            for lead in (3 * 3600 + 600, 6 * 3600, 9 * 3600, 14 * 3600, 20 * 3600):
                mark = len(self.logs())
                self.set_clock(aos - lead)
                kind, a, _, window, text, now = self.pass_footer_after(mark)
                if kind == 3 and a - now > 7200:
                    break
            else:
                raise AssertionError("No pass more than two hours ahead in five tries")
            if not PASS_CLOCK.match(text):
                raise AssertionError(f"Expected a clock time {a - now} s ahead, got {text!r}")
            self.check_pass_max(mark)
            shot("aos-clock")
            # The 12 hour style changes the same text to AM or PM, at the next redraw.
            self.run("emu-time-format", "--format", "12h")
            twelve = self.wait_footer(rf"AOS (?:{WEEKDAY} )?\d{{1,2}}:\d\d [AP]M$", timeout=30)
            print(f"{self.platform}: 24 hour {text!r}, 12 hour {twelve!r}", flush=True)
            shot("aos-clock-12h")
        finally:
            self.run("emu-time-format", "--format", "24h")
            self.set_clock(clock_at_start + int(time.monotonic() - started))
            self.capture({"CFG_SHOW_EVENT": 0})

    def check_interaction(self, name, reference, objects):
        # Reset settings and location so each named case can be run on its own.
        _, (_, _, now), _ = self.capture(BASE_SETTINGS)
        self.capture(fixture_message(reference, now))
        if name == "ui-banner":
            self.capture({"CFG_BANNER": 1})
            previous = self.selection[0]
            captures = self.quick_interactions([
                ("click", "select", 0.1), ("capture",),
                ("click", "back", 0.1), ("capture",),
                ("click", "select", 0.1), ("capture",),
                ("click", "select", 0.9), ("capture",),
            ])
            screen, (catalog, _, _), _, _, _ = captures[0]
            if catalog != (previous + 1) % len(objects) or screen[0] != "1":
                raise AssertionError("Select did not open the next catalog banner")
            if captures[1][0][0] != "0":
                raise AssertionError("Back did not dismiss the banner")
            if captures[2][1][0] != (previous + 2) % len(objects) or captures[2][0][0] != "1":
                raise AssertionError("Select did not reopen the next catalog banner")
            screen, (catalog, _, _), _, _, _ = captures[3]
            if catalog != (previous + 1) % len(objects) or screen[0] != "1":
                raise AssertionError("Long Select on the banner did not select the previous catalog")
        elif name == "ui-catalog-visibility":
            self.check_catalog_visibility(objects)
        elif name == "ui-phone-catalog":
            self.check_phone_catalog(objects)
        elif name == "ui-ngc-list":
            self.check_ngc_list(objects)
        elif name == "ui-custom-lists":
            self.check_custom_lists(objects)
        elif name == "ui-favorites":
            self.check_favorites(objects)
        elif name == "ui-satellite-elements":
            self.check_satellite_elements(objects)
        elif name == "ui-repeat":
            self.navigate(1, 0, objects)
            self.capture({"CFG_BANNER": 1})
            captures = self.quick_interactions([
                ("click", "down", 0.1), ("capture",),
                ("click", "down", 1.2), ("capture",),
                ("wait", 0.5), ("capture",),
                ("click", "down", 0.1), ("capture",),
                ("click", "up", 1.2), ("capture",),
            ])
            start = captures[0][1][1]
            catalog, end, _ = captures[1][1]
            if catalog != 1 or not 2 <= (end - start) % len(objects[1]) <= 10:
                raise AssertionError("Holding Down did not repeat object navigation")
            if captures[2][1][1] != end:
                raise AssertionError("Object navigation continued after release")
            reverse_start = captures[3][1][1]
            reverse = captures[4][1][1]
            if captures[4][1][0] != 1 or not 2 <= (reverse_start - reverse) % len(objects[1]) <= 10:
                raise AssertionError("Holding Up did not repeat object navigation")
        elif name == "ui-flashlight":
            self.capture({"CFG_FLASHLIGHT_ENABLED": 1})
            captures = self.quick_interactions([
                ("click", "select", 0.9), ("capture",), ("wait", 1.2),
                ("click", "select", 0.9), ("capture",),
            ])
            for expected, capture in zip(("1", "0"), captures):
                if capture[3][0] != expected:
                    raise AssertionError(f"Long Select did not set flashlight to {expected}")
        elif name == "ui-location-refresh":
            capture = self.quick_interactions([
                ("click", "down", 0.9), ("capture",),
            ])[0]
            if capture[0][0] != "1" or capture[4] != "Updating location...":
                raise AssertionError("Long Down did not show the location refresh notice")
        elif name == "ui-main-layout":
            for precise in (0, 1) if supports_precise_display(self.platform) else (0,):
                for inverted in (0, 1):
                    screen, _, rows = self.capture({"CFG_PRECISION": precise, "CFG_INVERT": inverted})
                    image = self.output / f"{name}.png"
                    self.screenshot(image)
                    validate_main_layout(image, self.platform, rows, inverted)
                    image.unlink()
            screen, _, rows = self.capture({"LOC_ERROR": 2})
            if self.details[2] != "4" or screen[0] != "0":
                raise AssertionError("Expected the main screen with the location warning icon")
            image = self.output / f"{name}.png"
            self.screenshot(image)
            validate_main_layout(image, self.platform, rows, True)
            image.unlink()
        elif name == "ui-weather":
            self.navigate(1, 7, objects)
            self.capture({"LOC_LAT_E6": 90000000, "LOC_LON_E6": 0,
                          "LOC_ALT_M": 0, "LOC_ALT_VALID": 1, "LOC_ACC_M": 0,
                          "LOC_SOURCE": 1, "LOC_TIME": now})
            self.capture({"CFG_USE_WEATHER": 1, "CFG_REFRACTION": 1,
                          "CFG_PRECISION": 1, "WX_TEMP_DC": -1000,
                          "WX_TEMP_UNIT": 0, "WX_EXPIRES": now + 3600})
            cold_screen = self.capture()[0]
            if self.details[4] != "-100\u00b0C":
                raise AssertionError(f"Weather temperature missing from screen state: {self.details[4]!r}")
            warm_screen = self.capture({"WX_TEMP_DC": 800, "WX_TEMP_UNIT": 0,
                                        "WX_EXPIRES": now + 3600})[0]
            precise = supports_precise_display(self.platform)
            cold = parse_angles((cold_screen[4], cold_screen[5]), precise)[1]
            warm = parse_angles((warm_screen[4], warm_screen[5]), precise)[1]
            if cold - warm < 0.04:
                raise AssertionError(f"Weather did not affect refraction: cold={cold}, warm={warm}")
            self.capture({"WX_CLEAR": 1})
            if self.details[4]:
                raise AssertionError("Cleared weather is still displayed")
        elif name == "ui-fields":
            self.capture({"CFG_SHOW_TIME": 1, "CFG_SHOW_MAG": 1,
                          "CFG_SHOW_EVENT": 1, "CFG_LABEL_MODE": 1})
            self.navigate(0, 0, objects)
            deadline = time.monotonic() + 20
            while True:
                screen, _, _ = self.capture()
                if self.details[5] or time.monotonic() >= deadline:
                    break
            if not self.details[3] or not self.details[5] or not self.details[6]:
                raise AssertionError("Enabled clock, event, or magnitude is missing from screen state")
            if screen[3] != (objects[0][0]["name"] or objects[0][0]["id"]):
                raise AssertionError("Name label mode was not applied")
            self.capture({"CFG_SHOW_TIME": 0, "CFG_SHOW_MAG": 0, "CFG_SHOW_EVENT": 0})
            if self.details[3] or self.details[5] or self.details[6]:
                raise AssertionError("Disabled clock, event, or magnitude is still displayed")
        elif name == "ui-location-error":
            self.capture({"LOC_ERROR": 2})
            if self.details[2] != "4":
                raise AssertionError("Location error with a saved fix did not show a warning")
            self.capture(fixture_message(reference, now))
            if self.details[2] != "0":
                raise AssertionError("Location warning did not clear after a new fix")
        elif name == "ui-filter-elevation":
            self.navigate(1, 0, objects)
            self.capture({"LOC_LAT_E6": 90000000, "LOC_LON_E6": 0,
                          "LOC_ALT_M": 0, "LOC_ALT_VALID": 1, "LOC_ACC_M": 0,
                          "LOC_SOURCE": 1, "LOC_TIME": now,
                          "CFG_MIN_ELEV_ENABLED": 1, "CFG_MIN_ELEV": 60})
            capture = self.quick_interactions([
                ("click", "down", 0.1), ("wait", 0.8), ("capture",),
            ])[0]
            catalog, obj, _ = capture[1]
            if catalog != 1 or obj != 33:
                raise AssertionError("Altitude filter did not skip lower stars")
            if capture[3][1] == "1":
                self.quick_interactions([("click", "down", 0.1), ("capture",)])
        elif name == "ui-filter-no-match":
            self.navigate(1, 0, objects)
            self.capture({"CFG_MAX_MAG_ENABLED": 1, "CFG_MAX_MAG": -2})
            previous = self.selection
            capture = self.quick_interactions([("click", "down", 0.1), ("capture",)])[0]
            screen, (catalog, obj, _), _, _, banner = capture
            if (catalog, obj) != previous or screen[0] != "1" or \
                    banner != "No objects match filters":
                raise AssertionError("No-match filter did not preserve selection and show a notice")
        elif name == "ui-filter-bypass":
            # Canopus (Brightest Stars #1, magnitude -0.72, Dec -53) is below the horizon at the
            # north pole and fainter than the limit, so both filters would skip it.
            self.navigate(1, 0, objects)
            self.capture({"LOC_LAT_E6": 90000000, "LOC_LON_E6": 0,
                          "LOC_ALT_M": 0, "LOC_ALT_VALID": 1, "LOC_ACC_M": 0,
                          "LOC_SOURCE": 1, "LOC_TIME": now,
                          "CFG_MIN_ELEV_ENABLED": 1, "CFG_MIN_ELEV": 60,
                          "CFG_MAX_MAG_ENABLED": 1, "CFG_MAX_MAG": -1,
                          "TEST_CATALOG_FLAGS": 1})
            screen, (catalog, obj, _), _, _, banner = self.quick_interactions([
                ("click", "down", 0.1), ("wait", 0.8), ("capture",),
            ])[0]
            if (catalog, obj) != (1, 1) or screen[0] != "0":
                raise AssertionError(f"Filters were applied in a bypass catalog: "
                                     f"{(catalog, obj)}, banner {banner!r}")
            self.capture({"TEST_CATALOG_FLAGS": 0})
            # Only Sirius is bright enough, and it is below the horizon: nothing matches.
            # Capture at once, like ui-filter-no-match: the notice is brief.
            _, (catalog, obj, _), _, _, banner = self.quick_interactions([
                ("click", "up", 0.1), ("capture",),
            ])[0]
            if (catalog, obj) != (1, 1) or banner != "No objects match filters":
                raise AssertionError("Filters did not apply again with the catalog flags cleared")
        elif name == "ui-main-back":
            self.quick_interactions([("click", "back", 0.1), ("wait", 1.0), ("assert-stopped",)])
            self.set_app_running(True)
            time.sleep(1)
            self.configure()
        else:
            raise ValueError(f"Unknown interaction: {name}")
        return {"case": name}

    def firmware_resets(self):
        """Firmware resets seen on the console, or None when it was not captured."""
        if self.console is None or not self.console.connected:
            return None
        boots = self.console.boots() - self.boot_baseline
        # Without a running QEMU the install itself boots the watch: not a reset.
        return max(0, boots - (0 if self.qemu_was_running else 1))

    def restart_after_reset(self, label):
        """Reinstall (or reattach to) the app once the rebooted firmware is ready."""
        self.stop_logs()
        warmup.wait_until_ready(self.platform, label)
        time.sleep(warmup.MIN_UPTIME)
        self.reference_timestamp = self.reference_applied_at = None
        self.start(restart=True)

    def diagnostics(self, stage):
        alive = emulator_state.qemu_alive(self.platform)
        resets = self.firmware_resets()
        captured = resets is not None
        if resets:
            verdict = "emulator reset"
        elif alive is False:
            verdict = "emulator process exited"
        elif captured:
            verdict = "no emulator reset: log connection dropped or app error"
        else:
            verdict = "unknown: console not captured"
        return {"stage": stage, "qemu_alive": alive, "firmware_resets": resets,
                "reset_reasons": self.console.reset_reasons() if captured else [],
                "console_captured": captured, "verdict": verdict}

    def stop_logs(self):
        if self.console is not None:
            self.console.stop()
        if self.process is not None and self.process.poll() is None:
            os.killpg(self.process.pid, signal.SIGINT)
            try:
                self.process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(self.process.pid, signal.SIGTERM)
                self.process.wait(timeout=5)
        if self.log_file:
            self.log_file.close()

    def close(self):
        self.stop_logs()
        self.commands.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tier", choices=("sanity", "comprehensive"), default="sanity")
    parser.add_argument("--mode", choices=("release", "debug", "both"),
                        help="Default: both for sanity, release for comprehensive")
    parser.add_argument("--platform", action="append", help="Default: every targetPlatforms entry")
    parser.add_argument("--pbw", type=Path, help="Test an already built package (requires one mode)")
    parser.add_argument("--output", type=Path, default=ROOT / "build/emulator-tests")
    parser.add_argument("--case", action="append", default=[], metavar="GLOB",
                        help="Select named cases using shell-style patterns; repeatable")
    parser.add_argument("--group", action="append", choices=GROUPS, default=[],
                        help="Select a case group; repeatable and combined with --case")
    parser.add_argument("--list-cases", action="store_true", help="List selected cases and exit")
    parser.add_argument("--skip-install", action="store_true",
                        help="The --pbw was just installed by warmup.py: attach logs and "
                             "restart the app instead of reinstalling it")
    args = parser.parse_args()
    args.mode = args.mode or ("both" if args.tier == "sanity" else "release")
    project = json.loads((ROOT / "package.json").read_text())
    platforms = args.platform or project["pebble"]["targetPlatforms"]
    if any(p not in project["pebble"]["targetPlatforms"] or p not in SIZES for p in platforms):
        parser.error("Platform must be a supported targetPlatforms entry")
    if args.pbw and args.mode == "both":
        parser.error("--pbw requires --mode release or --mode debug")
    if args.skip_install and not args.pbw:
        parser.error("--skip-install requires --pbw (the package warmup.py installed)")
    if args.list_cases:
        command(["make", "-C", "test/astro", "references"])
        try:
            selected = select_cases(args.tier, reference_cases(args.tier, catalogs()),
                                    args.case, args.group)
        except ValueError as error:
            parser.error(str(error))
        for name, group in selected:
            print(f"{group:12} {name}")
        return
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    summary = {"tier": args.tier, "mode": args.mode, "platforms": platforms,
               "case_patterns": args.case, "groups": args.group,
               "success": False, "started": time.time()}
    try:
        run_suite(args, project, platforms, output)
        summary["success"] = True
    except (Exception, KeyboardInterrupt) as error:
        summary["error"] = str(error) or type(error).__name__
        raise
    finally:
        summary["finished"] = time.time()
        summary["reports"] = [str(path.relative_to(output)) for path in
                              (output / args.tier).glob("*/*/report.json")
                              if path.stat().st_mtime >= summary["started"]]
        (output / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")


def start_with_retry(emulator, label):
    """Start, retrying once only when the firmware reset during startup.

    The diorite firmware can reset during any install ("Event Queue Full").
    App errors and crashes do not reboot the firmware, so they still fail.
    Returns a record of the retry, or None.
    """
    try:
        emulator.start()
        return None
    except (RuntimeError, TimeoutError) as error:
        resets = emulator.firmware_resets()
        if not resets:
            raise
        retry = {"error": str(error), "firmware_resets": resets,
                 "reset_reasons": emulator.console.reset_reasons()}
    print(f"{label}: firmware reset during startup ({retry['error']}); "
          f"retrying startup once", flush=True)
    for reason in retry["reset_reasons"]:
        print(f"  reset reason: {reason}", flush=True)
    emulator.restart_after_reset(label)
    return retry


def flash_bug_reset(emulator):
    """Reboot causes when the watch was reset by the QEMU flash bug (issue #142), else None."""
    deadline = time.monotonic() + RESET_CAUSE_WAIT
    while (resets := emulator.firmware_resets()) is not None:
        causes, match = emulator.console.flash_bug_resets()
        if resets and causes:
            return causes if match else None
        if time.monotonic() >= deadline:
            break
        time.sleep(0.5)
    return None


def run_case(emulator, report, label, name, check):
    """Run a case, retrying once per run only when the QEMU flash bug reset the watch.

    A wrong result, an app error or crash, and any other reboot still fail.
    """
    report["active_case"] = name
    print(f"{label}: {name}", flush=True)
    try:
        result = check()
    except Exception as error:
        causes = None if "case_retry" in report else flash_bug_reset(emulator)
        if not causes:
            raise
        report["case_retry"] = {"case": name, "error": str(error), "reset_causes": causes,
                                "reset_reasons": emulator.console.reset_reasons()}
        message = (f"{label}: {name}: emulator flash bug reset the watch "
                   f"({', '.join(causes)}; issue #142); retrying the case once")
        print(f"::warning::{message}" if os.environ.get("GITHUB_ACTIONS") else message, flush=True)
        print(f"  failure: {error}", flush=True)
        emulator.restart_after_reset(label)
        result = check()
    report["cases"].append(result)


def collect_diagnostics(report, emulator):
    # Collect before any screenshot: pebble commands can relaunch a dead QEMU.
    stage = "case" if "active_case" in report else "startup"
    try:
        return emulator.diagnostics(stage)
    except Exception as error:  # Diagnostics must never hide the real failure.
        return {"stage": stage, "qemu_alive": None, "firmware_resets": None,
                "reset_reasons": [], "console_captured": False,
                "verdict": f"unknown: diagnostics failed ({error})"}


def print_diagnostics(diagnostics, emulator, directory, mode, platform):
    print(f"{mode}/{platform}: diagnostics: {diagnostics['verdict']} "
          f"(stage {diagnostics['stage']}, qemu alive {diagnostics['qemu_alive']}, "
          f"firmware resets {diagnostics['firmware_resets']})", flush=True)
    for reason in diagnostics["reset_reasons"]:
        print(f"  reset reason: {reason}", flush=True)
    try:
        emulator.commands.flush()
    except (AttributeError, ValueError, OSError):
        pass
    for name in ("app.log", "commands.log"):
        print(f"--- {name} (last 30 lines) ---", flush=True)
        print(emulator_state.printable_tail(directory / name, 30), flush=True)


def run_suite(args, project, platforms, output):
    command(["make", "-C", "test/astro", "references"])
    objects = catalogs()
    cases = reference_cases(args.tier, objects)
    selected = select_cases(args.tier, cases, getattr(args, "case", []),
                            getattr(args, "group", []))
    selected_names = {name for name, _ in selected}
    pointing = [case for case in cases if case.name in selected_names]
    interactions = [name for name, _ in selected if name in INTERACTIONS]
    modes = ("release", "debug") if args.mode == "both" else (args.mode,)
    failures = []
    for mode in modes:
        if args.pbw:
            pbw = args.pbw.resolve()
        else:
            command(["pebble", "build", "--", f"--mode={mode}"])
            packages = list((ROOT / "build").glob("*.pbw"))
            if len(packages) != 1:
                raise ValueError("Expected exactly one built PBW")
            pbw = output / f"{mode}.pbw"
            shutil.copyfile(packages[0], pbw)
        with zipfile.ZipFile(pbw) as package:
            appinfo = json.loads(package.read("appinfo.json"))
        expected_uuid = project["pebble"]["uuid"] if mode == "release" else DEBUG_UUID
        if appinfo["uuid"] != expected_uuid:
            raise ValueError(f"PBW does not match {mode} identity")
        for platform in platforms:
            directory = output / args.tier / mode / platform
            directory.mkdir(parents=True, exist_ok=True)
            for name in ["failure.png", *(f"{case.name}.png" for case in pointing)]:
                (directory / name).unlink(missing_ok=True)
            emulator = Emulator(platform, pbw, directory, appinfo)
            emulator.skip_install = getattr(args, "skip_install", False)
            report = {"tier": args.tier, "mode": mode, "platform": platform,
                      "total": len(selected), "selected": [name for name, _ in selected],
                      "cases": [], "skipped": []}
            quarantine = CLOCK_CHANGE_QUARANTINE.get((mode, platform))
            try:
                retry = start_with_retry(emulator, f"{mode}/{platform}")
                if retry:
                    report["startup_retry"] = retry
                if "live-clock-change" in selected_names and quarantine:
                    report["skipped"].append({
                        "case": "live-clock-change", "issue": quarantine,
                        "reason": "Known live-clock failure; re-enable this case before closing the bug",
                    })
                    print(f"{mode}/{platform}: SKIPPED live-clock-change ({quarantine})", flush=True)
                elif "live-clock-change" in selected_names:
                    run_case(emulator, report, f"{mode}/{platform}", "live-clock-change",
                             lambda: emulator.check_clock_change(cases, objects))
                for case in pointing:
                    if case.precise and not supports_precise_display(platform):
                        reason = "0.01-degree display is unavailable on 64 KB platforms"
                        report["skipped"].append({"case": case.name, "reason": reason})
                        print(f"{mode}/{platform}: SKIPPED {case.name} ({reason})", flush=True)
                        continue
                    run_case(emulator, report, f"{mode}/{platform}", case.name,
                             lambda: emulator.check(case, objects, live_clock=not quarantine))
                    (directory / f"{case.name}.png").unlink()
                for name in interactions:
                    run_case(emulator, report, f"{mode}/{platform}", name,
                             lambda: emulator.check_interaction(name, cases[0], objects))
                report["success"] = True
                report.pop("active_case", None)
            except KeyboardInterrupt:
                report["success"] = False
                report["error"] = "Interrupted"
                raise
            except Exception as error:
                report["success"] = False
                report["error"] = str(error)
                report["diagnostics"] = collect_diagnostics(report, emulator)
                report["evidence"] = ["app.log", "commands.log", "console.log", "failure.png"]
                if "active_case" in report:
                    failed_screen = directory / f"{report['active_case']}.png"
                    if failed_screen.exists():
                        report["evidence"].append(failed_screen.name)
                # Preserve the failure while making a best-effort screen capture.
                try:
                    emulator.screenshot(directory / "failure.png")
                except (RuntimeError, subprocess.TimeoutExpired) as capture_error:
                    report["capture_error"] = str(capture_error)
                failures.append(f"{mode}/{platform}: {error}")
                print(f"{mode}/{platform}: FAILED: {error}", flush=True)
                print_diagnostics(report["diagnostics"], emulator, directory, mode, platform)
            finally:
                report["passed"] = len(report["cases"])
                try:
                    emulator.close()
                finally:
                    (directory / "report.json").write_text(json.dumps(report, indent=2) + "\n")
                    # A retried run keeps its logs as evidence of the reset.
                    if report.get("success") and "case_retry" not in report:
                        emulator.log_path.unlink()
                        (directory / "commands.log").unlink()
                        (directory / "console.log").unlink(missing_ok=True)
    if failures:
        raise AssertionError("\n".join(failures))
    print(f"{args.tier}: passed all enabled cases for {len(platforms)} platform(s), {len(modes)} mode(s)")


if __name__ == "__main__":
    main()
