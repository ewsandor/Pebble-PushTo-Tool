# PushTo Tool: agent instructions

PushTo Tool is a Pebble watchapp (C, Pebble SDK 4.44) for visual astronomy. It
shows the live altitude and azimuth of a target so a manual alt-az telescope can
be aimed with a setting circle. `README.md` describes the features and test
suites. `docs/DESIGN.md` is the design and as-built record: requirements,
platform constraints, architecture and algorithms. Read the relevant section
before changing behavior, and update it when you change what it describes.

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
- `src/pkjs/`: phone side (location, weather, Clay settings page).
- `catalogs/`, `ephemeris/` and `tools/`: source data and builders. `wscript`
  regenerates `resources/generated/` on every build.
- `test/astro` (host C), `test/tools` (Python), `test/pkjs` (JS) and `test/emulator` (acceptance suites).

## Conventions

- C99, warnings are errors. Use `prv_` for file-local functions, `s_` for
  file-local state, and a module prefix for public API (`astro_`, `catalog_`, ...).
- No hardware FPU: double-precision `libm` is soft-float. Don't use the SDK trig
  lookups for astronomy (not accurate enough). `snprintf` has no `%f`; format
  numbers with fixed-point code.
- In `astro/`: angles are radians, `*_deg` names are degrees, longitude is
  east-positive, there is no heap allocation, and each function's header cites
  its source (for example Meeus).

## Verify every change

A successful build is not enough: build, run it, look at it and read the logs.
Claude Code has project skills for each step: `pebble-build` (SDK setup, build,
size), `pebble-debug` (emulator, screenshots, logs, connection problems),
`pebble-test` (host checks and acceptance suites) and `pebble-stack` (stack budget).

```bash
pebble build                                   # release; debug: pebble build -- --mode=debug
pebble install --emulator emery --vnc          # --vnc on every emulator command when headless
pebble screenshot --emulator emery --vnc --scale 1 --no-open shot.png
pebble emu-button --emulator emery --vnc click select
python3 test/emulator/run.py --tier sanity     # PR gate (release + debug, all platforms)
```

- Before a PR, run the host checks and the sanity tier. The README's "Emulator
  acceptance suites" section has the commands, focused runs and the release tier.
- Compare each screenshot with what was asked, and fix differences before you stop.
- Reuse an installed SDK (`command -v pebble`, `pebble sdk list`); don't reinstall it.
- Keep `pebble logs` or `--logs` open only while you need the output. On a real
  watch, an open log stream keeps Bluetooth on and drains the batteries.
- `Connection refused` from emulator commands in an IPv4-only container: see the
  `pebble-debug` skill (`.claude/skills/pebble-debug/SKILL.md`).

## SDK documentation

https://developer.repebble.com has the SDK guides and API reference. The index
is https://developer.repebble.com/llms.txt. Add `.md` to any page URL for
Markdown, for example https://developer.repebble.com/guides/events-and-services/buttons.md.
