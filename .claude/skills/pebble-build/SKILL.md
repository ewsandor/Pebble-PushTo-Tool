---
name: pebble-build
description: Set up the Pebble SDK and build the PushTo Tool watchapp (release or debug), then check code and RAM size per platform. Use before any emulator run, when a build fails, when the SDK or `pebble` command is missing, or when a change may affect memory on the 64 KB platforms.
---

# Building PushTo Tool

## 1. Make sure the toolchain exists

```bash
export PATH="$HOME/.local/bin:$PATH"
command -v pebble && pebble sdk list
```

If `pebble` is missing, install the same versions CI uses
(`.github/actions/setup-pebble/action.yml`):

```bash
uv tool install pebble-tool==5.2.0     # pip install uv first if needed
pebble sdk install 4.44
pebble sdk activate 4.44
npm ci                                  # Clay config page dependency
```

- The SDK downloads from `sdk.repebble.com` (and lists from `dash.repebble.com`).
  In a cloud sandbox, a `ProxyError ... 403 Forbidden` on those hosts means the
  environment's network policy must allow them; package registries alone are not enough.
- Ignore the "A new pebble-tool is available" banner; CI pins 5.2.0.
- The first `pebble build` after setup runs `configure`; later builds take ~10 s.

## 2. Build

```bash
pebble build                       # release (default)
pebble build -- --mode=debug       # debug: defines ASTRO_DEBUG, app name "PushTo Tool Debug"
```

- Output: `build/<checkout folder name>.pbw` (`build/*.pbw`), plus `build/<platform>/pebble-app.elf`.
- Release and debug overwrite the same PBW. Copy it aside before building the
  other mode if you need both.
- `ld: warning: ... LOAD segment with RWX permissions` is normal for every
  platform. Treat any other warning as a problem.
- `wscript` regenerates `resources/generated/*.bin` from `catalogs/` and
  `ephemeris/` on every build.

## 3. Check size, especially on the 64 KB platforms

`targetPlatforms` in `package.json` is basalt, chalk, diorite, emery, flint, gabbro.
diorite and flint have the least app RAM. `wscript` defines `ASTRO_LOW_MEMORY`
for flint, basalt, chalk and diorite.

```bash
SIZE=~/.local/share/pebble-sdk/SDKs/current/toolchain/arm-none-eabi/bin/arm-none-eabi-size
for p in diorite flint emery; do $SIZE build/$p/pebble-app.elf | tail -1; done
```

Compare text+data+bss with a build of the base commit (`git stash`, build, record,
`git stash pop`) and report the difference in the PR. The free heap at runtime is
logged at startup: `Pebble PushTo Tool started; free heap: N bytes` (debug build).

## Next steps

- Look at the result on an emulator: the `pebble-debug` skill.
- Run the acceptance tests: the `pebble-test` skill.
