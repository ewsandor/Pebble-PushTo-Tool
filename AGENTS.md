# PushTo Tool: agent instructions

These instructions are for any coding agent (Claude Code, GitHub Copilot,
Cursor, ...) in any environment: a local machine, CI or a cloud sandbox.

PushTo Tool is a Pebble watchapp (C, Pebble SDK 4.44) for visual astronomy. It
shows the live altitude and azimuth of a target so a manual alt-az telescope can
be aimed with a setting circle. `README.md` describes the features and test
suites. The design and as-built record (requirements, platform constraints,
architecture and algorithms) is one file per section under `docs/design/`; the index
`docs/DESIGN.md` links them. Read the relevant file before changing behavior, and update
it when you change what it describes. Section numbers are stable, so `DESIGN.md §7.9` names
section 7.9 wherever it is. The large sections 7, 8 and 12 have a short index file
(`07_00-...`) and one file per subsection (`07_01-...`).

## Platforms

`targetPlatforms` in `package.json`: basalt, chalk, diorite, emery, flint, gabbro.

- Required: emery (200×228), flint (144×168, B/W) and gabbro (260×260, round).
  Best effort: basalt, chalk (180×180, round) and diorite (B/W).
  Aplite is not supported (24 KB RAM).
- flint, basalt, chalk and diorite have 64 KB of app RAM. `wscript` defines
  `ASTRO_LOW_MEMORY` for them. Check size on these platforms when adding code or data.
- App stack is about 2 KB. Watch it on paths that compute positions or draw text.
- Check round (chalk, gabbro) and small screens (diorite, flint) separately.

## Source map

- `src/c/pebble_pushto_tool.c`: `main()` and app coordinator (events, selection, filters, banners, flashlight).
- `src/c/ui/`: main window drawing. `src/c/services/`: settings, location, l10n.
- `src/c/catalog/`: catalog resources. `src/c/astro/`: time, coordinates, ephemeris, rise/set.
- `src/c/util/`: shared headers (`bytes.h` little-endian readers, `timer.h` `cancel_timer`, `format.[ch]`
  fixed-point formatting). `src/c/services/persist_keys.h`: every persist key and the free ranges.
- `src/pkjs/`: phone side (location, weather, Clay settings page).
- `catalogs/`, `ephemeris/` and `tools/`: source data and builders. `wscript`
  regenerates `resources/generated/` on every build.
- `test/astro` (host C), `test/tools` (Python), `test/pkjs` (JS) and `test/emulator` (acceptance suites).

## Conventions

- Use the established term or convention from the wider community (astronomy, satellite tracking,
  Pebble) in the interface, docs and code, for example "NGC number", "NORAD catalog number" and
  "limiting magnitude". Coin one only where none exists.
- C99, warnings are errors. Use `prv_` for file-local functions, `s_` for
  file-local state, and a module prefix for public API (`astro_`, `catalog_`, ...).
- No hardware FPU: double-precision `libm` is soft-float. Don't use the SDK trig
  lookups for astronomy (not accurate enough). `snprintf` has no `%f`; format
  numbers with fixed-point code.
- No `<math.h>` library functions in app code: use `src/c/astro/astro_math.h` (sqrt,
  atan2, sincos, exp/log, floor, lround, fmin/fmax, isfinite).
  `tools/check_libm.py` fails CI if any libm symbol is linked.
- Write persist storage only when a value changes; debounce writes caused by user input.
- Log with `ASTRO_LOG`/`ASTRO_LOG_CODE` (`src/c/logging.h`). Each message text must be unique
  in `src/c` (`test/tools/test_log_messages.py`): debug logs carry no file:line, and release
  error logs carry no text.
- Display resolution (0.01°) is the accuracy threshold for algorithms and data: drop any term or
  precision that cannot change a displayed value, and budget the total of dropped terms against
  `docs/design/07_09-accuracy-budget-vs-display-resolution.md` (§7.9; not per term).
- In `astro/`: angles are radians, `*_deg` names are degrees, longitude is
  east-positive, there is no heap allocation, and each function's header cites
  its source (for example Meeus).

## Toolchain

Node 24 and Python 3.10-3.13. The pebble-tool and SDK versions are pinned in
`tools/setup_env.sh`. Run it to install or repair the toolchain (pebble-tool, SDK,
IPv4 shim, `npm ci`); CI and Copilot run it via `.github/actions/setup-pebble`.
Check for an existing install first (`command -v pebble`, `pebble sdk list`).

## Verify every change

A successful build is not enough: build, run it, look at it and read the logs.
Step-by-step procedures are in `.claude/skills/<name>/SKILL.md`. Claude Code
loads them as skills, and any other agent can read them as plain Markdown:
`pebble-build` (build, size), `pebble-debug` (emulator, screenshots, logs,
connection problems), `pebble-test` (host checks, acceptance suites) and
`pebble-stack` (stack budget).

```bash
pebble build                                   # release; debug: pebble build -- --mode=debug
pebble install --emulator emery --vnc          # --vnc on every emulator command when headless
pebble screenshot --emulator emery --vnc --scale 1 --no-open shot.png
pebble emu-button --emulator emery --vnc click select
python3 test/emulator/run.py --tier sanity     # PR gate (release + debug, all platforms)
```

- Locally: host checks and the focused emulator groups for the change (the
  `pebble-test` skill's table), on one or two platforms. CI runs the full sanity tier
  (release + debug, all platforms) on every PR and on manual dispatch; let it, rather
  than repeating it locally. A manual dispatch is also a test tool: it can run chosen
  comprehensive groups, platforms or sanity modes on any pushed branch, and repeated
  reliability runs (the `pebble-test` skill has the inputs). The README's "Emulator
  acceptance suites" section has the commands.
- Compare each screenshot with what was asked, and fix differences before you stop.
- Keep `pebble logs` or `--logs` open only while you need the output. On a real
  watch, an open log stream keeps Bluetooth on and drains the batteries.
- `Connection refused` from emulator commands in an IPv4-only container: see the
  README's "IPv4-only containers" section.

## SDK documentation

https://developer.repebble.com has the SDK guides and API reference. The index
is https://developer.repebble.com/llms.txt. Add `.md` to any page URL for
Markdown, for example https://developer.repebble.com/guides/events-and-services/buttons.md.
