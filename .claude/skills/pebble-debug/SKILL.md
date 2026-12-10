---
name: pebble-debug
description: Run PushTo Tool on a Pebble emulator, drive its buttons, take and inspect screenshots, read APP_LOG output, and capture short-lived UI states such as banners and animations. Use to see a UI change, to reproduce a bug, or when emulator commands fail (connection refused, timeouts).
---

# Debugging PushTo Tool on the emulator

Build first (`pebble-build` skill). In a headless sandbox every emulator
command needs `--vnc`, and every command must name the same
`--emulator <platform>`.

```bash
export PATH="$HOME/.local/bin:$PATH"
P=emery                                  # basalt chalk diorite emery flint gabbro
pebble install --emulator $P --vnc
pebble screenshot --emulator $P --vnc --scale 1 --no-open shot.png   # then Read shot.png
pebble emu-button --emulator $P --vnc click down
```

Use `--scale 1` for screenshots only you inspect; use `--scale 6` for images
meant for people.

## Emulator startup problems

- **`[Errno 111] Connection refused`** has two causes:
  1. **pypkjs could not listen** (IPv4-only containers, such as cloud sessions).
     There is no listener on the pypkjs port from `/tmp/pb-emulator.json`
     (`/proc/net/tcp` if `ss` is missing), although `pgrep -af pypkjs` shows the
     process. gevent picks IPv6 for the wildcard address and fails silently. The
     cloud environment's setup script installs the fix below. To check:
     `ls "$(uv tool dir)"/pebble-tool/lib/python3*/site-packages/pebble_ipv4_shim.pth`.
     Elsewhere, install it into pebble-tool's own venv (not the repo). A
     `sitecustomize.py` doesn't work if the base Python already has one.

     ```bash
     SP=$("$(uv tool dir)/pebble-tool/bin/python" -c 'import sysconfig; print(sysconfig.get_paths()["purelib"])')
     cat > "$SP/pebble_ipv4_shim.py" <<'EOF'
     import socket
     try:
         import gevent.baseserver as _bs
     except ImportError:
         _bs = None
     if _bs is not None:
         _orig = _bs._parse_address
         def _parse_address(address):
             family, parsed = _orig(address)
             if family == socket.AF_INET6 and not parsed[0]:
                 return socket.AF_INET, ("0.0.0.0", parsed[1])
             return family, parsed
         _bs._parse_address = _parse_address
     EOF
     echo "import pebble_ipv4_shim" > "$SP/pebble_ipv4_shim.pth"
     ```

     pypkjs reads it only at startup, so run `pebble kill` and install again.
     No `PYTHONPATH` is needed. A `uv tool install --reinstall` of pebble-tool
     removes the shim.
  2. **A cold boot**: the first install after `pebble kill` can time out while
     the firmware boots. Run the same install again; the second attempt
     normally succeeds.
     Use `python3 test/emulator/warmup.py --platform $P --pbw <pbw>` to boot
     and install reliably before driving the app; it retries the install and
     prints each retry. Cause: a freshly booted, CPU-starved diorite (seen on
     2-vCPU CI runners, reproducible locally with `taskset -c 0`) can reset
     during the first install ("Event Queue Full") before the app starts.
  - In `/tmp/pb-emulator.json`, `qemu.serial` is the firmware debug console (a
     single-client TCP port; a reboot prints `Booting firmware`) and
     `qemu.monitor` accepts `system_reset` to reboot the watch.
- The emulator state (settings, selection) persists between installs.

- **No phone location**: pypkjs finds its location from the public IP through
  `api.ipify.org`. Where that host is blocked, the log shows
  `Phone geolocation failed: unknown error`; the test runner treats that line
  as fatal. Give the simulated phone a fixed location after the emulator starts
  (`parallel.py` does the same):
  `pebble emu-set-location --emulator $P --vnc 40 -105`.

## Logs

```bash
pebble build -- --mode=debug && pebble install --emulator $P --vnc
timeout 20 pebble logs --emulator $P --vnc > logs.txt 2>&1 &
# ...drive the app...
wait; grep -v PHONESIM logs.txt
```

- `ASTRO_LOG` (`src/c/logging.h`) prints only in debug builds, except errors,
  which always print with the prefix `ASTRO_ERROR`.
- `[PHONESIM] Exception decoding QemuInboundPacket.footer` and
  `Phone geolocation failed` are emulator noise.
- Always stop a log stream when done (`timeout` or kill it). On a real watch, an
  open stream drains the battery.

## App controls (for driving it)

| Screen | Button | Action |
|---|---|---|
| Main | Up / Down | Previous / next object (opens the banner when enabled) |
| Main | Select / hold Select | Next catalog / flashlight |
| Main | Hold Down | Refresh location |
| Banner | Up / Down (hold repeats) | Previous / next object |
| Banner | Select / hold Select | Next / previous catalog |
| Banner | Back | Close the banner |

The selection banner closes 1.5 s after the last press (`BANNER_MS`); notices
close after 1 s (`NOTICE_MS`).

## Capturing short-lived states

Each `pebble emu-button` or `pebble screenshot` call takes about 1–3 s, which is
longer than the banner and much longer than the screen transitions
(`SLIDE_MS` 200 ms, `CRT_MS` 250 ms in `src/c/ui/main_window.c`).

- To press twice inside the banner window, use one command:
  `pebble emu-button --emulator $P --vnc click down --repeat 2 --interval 300`.
- To see an animation mid-way, temporarily raise its duration (for example to
  20000), use `AnimationCurveLinear`, and raise `BANNER_MS` in
  `src/c/pebble_pushto_tool.c` so the banner stays open. Back both files up
  first, build, copy the PBW elsewhere, restore the files at once and check that
  `git diff` shows only intended changes. Then install the copied PBW and take
  screenshots in a loop (about one per second) after each button press. Pillow
  can assemble the frames into a contact sheet or a GIF for review.
- A `TEST_CAPTURE` app message (used by the test runner) stops any running
  transition so captures show the settled screen.
- To compare several states, paste screenshots side by side with Pillow and
  read the single combined image.

## Check every platform

Round screens (chalk, gabbro) and the smaller 144×168 screens (basalt, diorite,
flint) lay out differently from emery. Check each materially different state on
at least one round and one small platform before finishing.
