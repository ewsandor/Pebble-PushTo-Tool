---
name: pebble-test
description: Run PushTo Tool's automated checks — host unit tests for the astronomy code, tools and phone JS, and the emulator acceptance suites (sanity PR gate, comprehensive release tier, focused cases). Use after a change, before opening a PR, or to triage a CI failure.
---

# Testing PushTo Tool

Full details are in the README section "Emulator acceptance suites". Build
setup is in the `pebble-build` skill.

## 1. Host checks (fast, no emulator)

```bash
make -C test/astro                              # C astronomy tests
python3 -m unittest discover -s test/tools -v   # catalog/ephemeris/release tooling
node test/pkjs/companion.test.js                # phone-side JS
node test/pkjs/catalog_blob.test.js             # phone catalog encoder
node test/pkjs/satellites.test.js               # satellite elements on the phone
node test/pkjs/ngc.test.js                      # NGC/IC catalog on the phone
node test/pkjs/list_parser.test.js              # custom list text
node test/pkjs/lists.test.js                    # custom lists on the phone
make -C test/astro references                   # needed by the emulator runner tests
python3 -m unittest discover -s test/emulator -v
```

## 2. Emulator acceptance suites

Don't do interactive work on an emulator while the runner uses it: the runner
changes time, location, settings and selection.

If a run fails immediately with `App/emulator error` and `[Errno 111] Connection
refused` in `<output>/<tier>/<mode>/<platform>/app.log`, the emulator never
accepted a connection. In IPv4-only containers, check that the IPv4 shim is
installed, as described under "Emulator startup problems" in the
`pebble-debug` skill. A cold emulator can also outlast the runner's wait, so
warm each platform's emulator up first with `warmup.py`. It sets the phone
location, then retries only the initial install and prints each retry:

```bash
python3 test/emulator/warmup.py --platform emery --pbw build/*.pbw
python3 test/emulator/run.py --tier sanity --mode release --platform emery \
  --pbw build/*.pbw --skip-install   # reuse the warm-up's install
```

Root cause of the intermittent startup failure: a freshly booted, CPU-starved
diorite (seen on 2-vCPU CI runners, reproducible locally with `taskset -c 0`)
can reset during the first install ("Safely rebooted due to Event Queue Full")
before the app starts. It hits any install within about 20–30 s of a boot, so
the warm-up waits until the firmware has been up 60 s before installing and
reports any retry. Do not shorten that wait. The runner also retries startup
once if the firmware resets during its own install (`startup_retry` in
`report.json`); a second reset, or any failure without a reset, still fails.

The runner also retries one case per run when a QEMU flash emulation bug reset the
watch (`case_retry` in `report.json`; issue #142, README "Case retry"). Do not
widen the reboot causes it accepts: `HardFault` can be an app stack overflow.

The runner also fails with `App/emulator error` when the log contains any
"error", including the phone simulator's `Phone geolocation failed: unknown error`.
Find the matching line with the runner's own pattern:

```bash
python3 -c "import sys; sys.path.insert(0,'test/emulator'); import run; \
log=open('build/emulator-tests/sanity/release/emery/app.log').read(); \
[print(repr(log[max(0,m.start()-120):m.end()+40])) for m in run.FATAL.finditer(log)]"
```

```bash
export PATH="$HOME/.local/bin:$PATH"
python3 test/emulator/run.py --tier comprehensive --list-cases           # discover cases
python3 test/emulator/run.py --tier sanity --mode release --platform emery  # one platform
python3 test/emulator/run.py --tier sanity --mode debug --platform chalk --group navigation
python3 test/emulator/run.py --tier sanity           # full PR gate: both modes, all platforms
python3 test/emulator/run.py --tier comprehensive    # release tier
```

- Groups: `pointing`, `clock`, `navigation`, `weather`, `display`, `filters`.
  `--case` takes a name or a quoted glob (`--case 'horizons-00?'`).
- `--pbw build/*.pbw` with a single `--mode` reuses a build.
- Each platform takes several minutes; the full gate is long, so leave it to CI
  (section 4). Run long local suites in the background and do other work meanwhile.
- Reports go to `build/emulator-tests` (or `--output`). Only failures keep logs
  and screenshots. A clock-change quarantine (none is active) is reported as
  skipped, not passed.
- On Linux with user namespaces, `python3 test/emulator/parallel.py --tier sanity --jobs 2`
  runs isolated workers in parallel. It needs `unshare`, `bwrap` and `ip`.
- Warm up with `warmup.py` before a run. If a run still fails, read the
  `diagnostics:` line (or `report.json` `diagnostics.verdict`) and `console.log`
  in the failure directory before blaming the change. An "emulator reset"
  verdict at startup is an emulator issue: rerun that platform.
- On the 64 KB watches the app stack is only about 2 KB, and firmware resource
  reads and text drawing run on it. A watch that stops answering
  (`send-app-message failed`) or resets to "Install an app to continue" after a
  UTC change or catalog switch points to a stack overflow (#71). Keep large
  locals out of functions that stay on the stack during ephemeris reads. Before
  blaming a change, run the same suite on a base PBW (built from the base commit)
  on a freshly started emulator (`pebble kill` first). A crashed emulator can make
  the next run fail with `Emulator log connection exited unexpectedly`.

## 3. What to run for a change

| Change | Minimum |
|---|---|
| `src/c/astro`, ephemeris, catalogs | host checks, then `--group pointing` on one round and one rectangular platform |
| UI (`src/c/ui`, banner, navigation) | `--group navigation --group display` on emery, chalk and diorite, plus a visual check (`pebble-debug` skill) |
| `src/pkjs`, settings | `node test/pkjs/companion.test.js`, `--group weather --group filters` |
| Anything before a PR | host checks and the rows above, locally; the full `--tier sanity` runs in CI |

Focused runs don't replace the full gate. Say which tiers and platforms you
ran, and where, when reporting results.

## 4. Locally or in CI

`.github/workflows/build.yml` is both the gate and a test tool:
- Pull requests, merge queues and pushes to `main`: builds, host tests and the full
  sanity tier (release + debug, all six platforms, in parallel). `v*` tags add every
  comprehensive group, the release, store screenshots and publishing.
- Manual runs (`workflow_dispatch`) on any pushed branch run the suites you pick, in
  parallel jobs, and never release or publish. `tools/ci_matrix.py` turns the inputs
  into job matrices.

| Run locally | Leave to CI |
|---|---|
| Host checks, builds, size and stack measurements | Full `--tier sanity` before merge (the required `sanity` check) |
| The focused groups in the table above, on one or two platforms | Repeated reliability runs: dispatch the workflow N times on the branch and tally the results |
| Iterating on one comprehensive group, one platform | Comprehensive groups a change touches, on several platforms: dispatch them |
| | A failure seen only on CI runners (2 vCPU, cold emulators) |
| Reproducing one failing CI job, on that platform and mode | |

- Locally the emulators run one at a time: a full sanity run takes about 30–40
  minutes in a cloud container, against a few minutes in CI.
- Don't run the full sanity tier locally when a push is about to run it in CI.
  Run the quick local subset first, so a broken build doesn't cost a CI round.
- A branch without a PR gets no CI run on push; dispatch the workflow, or open the PR.
- Dispatch inputs (all optional):

  | Input | Default | Meaning |
  |---|---|---|
  | `sanity` | `true` | run the sanity tier |
  | `sanity_modes` | empty (both) | `release`, `debug` |
  | `comprehensive_groups` | empty (none) | groups from `run.py`'s `GROUPS`, or `all` |
  | `platforms` | empty (all) | platforms for both tiers, e.g. `emery,flint` |

  ```bash
  # Comprehensive pointing and clock on emery and flint, no sanity:
  gh api -X POST repos/ewsandor/Pebble-PushTo-Tool/actions/workflows/build.yml/dispatches \
    -f ref=<branch> -f 'inputs[sanity]=false' \
    -f 'inputs[comprehensive_groups]=pointing,clock' -f 'inputs[platforms]=emery,flint'
  # Full sanity tier (the default):
  gh api -X POST repos/ewsandor/Pebble-PushTo-Tool/actions/workflows/build.yml/dispatches -f ref=<branch>
  ```
- A dispatch with any input narrowed reports its summary job as `sanity (partial)`,
  so it can't satisfy the required `sanity` check. Only a full sanity dispatch
  reports `sanity`.
- Each manual run gets its own concurrency group, so N dispatches for a
  reliability check run side by side instead of cancelling each other.
- Unknown names in the inputs fail the `build` job with the list of valid ones.

## Writing new checks

The app reports rendered state when it receives a `TEST_CAPTURE` app message:
`TEST_SCREEN`, `TEST_DETAIL`, `TEST_ROW` and `TEST_BANNER` log lines from
`canvas_update` in `src/c/ui/main_window.c`. The runner (`test/emulator/run.py`)
parses them. Add new assertions there rather than comparing screenshots pixel by pixel.
