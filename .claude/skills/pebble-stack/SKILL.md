---
name: pebble-stack
description: Measure and reduce PushTo Tool's app stack use. Use when a change adds locals, inlining or call depth on paths that compute positions or draw text, when a watch reboots (not just the app crashing), or before a release. Covers the 2 KB stack budget, static call-chain depth, a runtime high-water probe on the emulator or a watch, and a margin test that reproduces the reboot.
---

# Stack analysis for PushTo Tool

## Why it matters

PebbleOS gives a native app a **2,048 B task stack**, including an MPU guard at
the bottom (`APP_STACK_NORMAL_SIZE` in PebbleOS `app_manager.c`). System calls
such as `resource_load_byte_range` run privileged **on that same stack**. If the
stack overflows inside a syscall, PebbleOS treats it as a kernel fault and
**reboots the watch** (`fault_handling.c`, "We're hosed!"). An overflow in
unprivileged app code only ends the app. See issue #66.

The deep paths are:
- Ephemeris reads: navigation or timer handler → `find_object`/`calculate_position`
  → `catalog_apparent` → `astro_ephemeris_position` → `vsop`/`pluto_heliocentric`
  → `ephemeris->read` (`catalog_resource_read`) → syscall.
- Text drawing: `canvas_update` → `graphics_draw_text`, which reads font glyphs
  through syscalls. This is the deepest path on emery.

PebbleOS frames underneath (event loop, click or render dispatch) and inside the
syscall add roughly 400–700 B to what the app's own frames show. Keep the
**measured** peak well under 2,048 B; about 300 B of headroom is the target.

Build setup is in the `pebble-build` skill and emulator setup in `pebble-debug`.
Scripts are in `.claude/skills/pebble-stack/scripts/`.

## 1. Static: frames and call-chain depth (no emulator)

Temporarily add the flags to `configure()` in `wscript`, right after
`ctx.load('pebble_sdk')`:

```python
    for platform in ctx.env.TARGET_PLATFORMS:
        flags = ['-fstack-usage', '-fcallgraph-info=su']
        ctx.all_envs[platform].append_value('CFLAGS', flags)
        ctx.all_envs[platform].append_value('LINKFLAGS', flags)  # LTO call graph
```

Then build and analyze:

```bash
pebble build            # release (LTO): build/<platform>/pebble-app.elf.ltrans0.ltrans.ci
S=.claude/skills/pebble-stack/scripts
python3 $S/depth.py --platform basalt navigation_pressed deferred_step inbox_received event_callback tick main
python3 $S/frames.py build/basalt/pebble-app.elf 25                    # largest frames
python3 $S/frames.py build/emery/pebble-app.elf 40 'canvas|draw_'      # filter by name
git checkout wscript    # never commit the flags
```

- Analyze the **release** build. LTO inlines differently from debug: it once
  inlined `init()` into `main()`, leaving its frame live under the whole event loop.
- `depth.py` prints the deepest chain overall, to `resource_load_byte_range`,
  and to `__indirect_call`. The ephemeris read callback runs at
  `__indirect_call`, and the syscall follows, so that depth is the critical one.
- Frames of SDK, libm and firmware code count as 0, so the numbers are the
  app's share only.
- `__kernel_rem_pio2` (648 B, newlib) runs only for `sin`/`cos` arguments above
  about 1.6e6 rad. Keep angles reduced before trig calls.

## 2. Runtime: high-water probe (emulator or watch)

The probe paints the stack below `main` at startup and logs
`STACK_PEAK n of 2048 bytes after <where>` whenever the peak grows. It assumes
PebbleOS puts the stack directly below the app image (`__pbl_app_info`), and it
disables itself with a log line if that does not hold. It is measurement-only:
**do not commit it.**

```bash
cp .claude/skills/pebble-stack/probe/stack_probe.[ch] src/c/
# In src/c/pebble_pushto_tool.c: #include "stack_probe.h",
# call stack_probe_init(); first in main() and stack_probe_deinit(); in deinit().
pebble build -- --mode=debug        # the probe is on in debug builds
```

- For the release build, add `-DSTACK_PROBE` to CFLAGS with the same temporary
  `wscript` edit, then run `pebble build`.
- **Attribute peaks:** call `stack_probe_check("name")` at the end of handlers.
  For rendering, wrap `canvas_update`'s body and check after it. Otherwise peaks
  are reported as "timer scan", which runs every 250 ms.
- **Emulator:** run
  `.claude/skills/pebble-stack/scripts/repro.sh basalt build/*.pbw /tmp/run.log`
  (IPv4-only containers need the shim from the `pebble-debug` skill).
  It drives the #66 steps and greps the `STACK_` lines.
- **Physical watch:** install the probe build with `pebble install --phone <ip>`,
  run `pebble logs --phone <ip>`, do the same steps by hand, then stop the log
  stream.
- **Compare:** always measure the base commit and your change with the same
  steps on the same platform. Copy each PBW aside before building the next one.

Reference numbers from #66 (release, emulator):

| Platform | Before | After |
|---|---|---|
| basalt | 1,888 B | 1,672 B |
| emery | 1,892 B | 1,704 B (render path) |

## 3. Margin test: reproduce the reboot

To check how much headroom remains, temporarily add a pad in
`catalog_resource_read` (`src/c/catalog/catalog.c`) before the syscall:

```c
  volatile uint8_t pad[192];
  pad[0] = 0; pad[sizeof(pad) - 1] = pad[0];
```

Build, then capture the firmware console while `repro.sh` runs:

```bash
S=.claude/skills/pebble-stack/scripts
($S/serial.sh basalt 170 /tmp/serial.txt &) ; sleep 1
$S/repro.sh basalt build/*.pbw /tmp/run.log; sleep 5
```

`serial.sh` prints the fault lines. An overflow in a syscall shows
`Hard fault handler`, `MMFARVALID` with an address in the guard, `Task: App`,
`Resetting!` and, after the reboot, `rebooted due to HardFault`. Before the #66
fix a 192 B pad rebooted basalt; after it, 320 B does not. Remove the pad
afterwards and check `git diff`.

The emulator underestimates real hardware: it has no Bluetooth controller and
uses a different flash driver. Treat emulator headroom below about 300 B as a bug.

## 4. Reducing stack use

These worked in #66:

- **Split merged frames.** Mark body-specific helpers `__attribute__((noinline))`
  so only the active branch's locals sit under a syscall (see
  `astro_ephemeris_position` in `src/c/astro/ephemeris.c`).
- **Move one-off locals out of the event loop.** Make `init` and helpers with
  large structs (`step_may_be_slow`'s `CatalogObject`) `noinline` so their
  frames are gone before the deep call.
- **Use smaller read buffers.** The Pluto buffer holds 3 rows (28 B each;
  2 × 52 B before #116). The trade-off is more syscalls.
- **Use static scratch buffers** for non-reentrant code, such as the drawing
  text buffers in `main_window.c`.

**Measure every change.** `noinline` can make a path deeper: splitting
`canvas_update`'s helpers grew the render path from 248 B to 376 B. Check
`frames.py` and the probe before keeping a change. Also report the `.text`
change (`pebble-build` skill), because 64 KB watches have about 9 KB of free
heap.
