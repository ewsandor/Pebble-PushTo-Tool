---
alwaysApply: true
---

## Project Overview

This is a Pebble smartwatch application written in C using the Pebble SDK.

## Supported Platforms

The app targets multiple Pebble watch models:
- aplite (Pebble classic)
- basalt (Pebble Time)
- chalk (Pebble Time Round)
- diorite (Pebble 2)
- emery (Pebble Time 2)
- flint (Pebble 2 Duo)
- gabbro (Pebble Round 2)

Alloy (embedded JavaScript) projects run on emery and gabbro only.

## Commands

```bash
# Build the app for all platforms
pebble build

# Clean build artifacts
pebble clean

# Install the app on specific emulator
pebble install --emulator basalt

# Screenshot the running emulator
pebble screenshot --scale 6 --no-open screenshot.png
```

If you need more information on the `pebble` command or a sub-command, append `--help`.

## Verify your work

After every change, build, install, look at the result and read the logs. Do not stop at a successful build.

```bash
pebble build
pebble install --emulator emery --logs   # streams APP_LOG output; Ctrl-C once the app is up
pebble screenshot --scale 6 --no-open screenshot.png   # then view screenshot.png
pebble emu-button click select                          # drive the app
pebble screenshot --scale 6 --no-open screenshot.png   # check the new state
```

`pebble logs --emulator emery` streams until Ctrl-C, so run it in a second terminal or in the background while you interact with the app, and stop it before moving on.

Only keep a connection open (`pebble logs`, `--logs`) while you actually need its output. On a physical watch (`--phone` / `--cloudpebble`), an open log stream keeps Bluetooth active and drains the battery of the watch and phone. Leave out `--logs` when you only need to install, and stop any log stream as soon as you have what you need.

Repeat with `--emulator <platform>` for each platform in `targetPlatforms` in package.json. Round displays (chalk, gabbro) and the smaller aplite/diorite screens need their own check.

### Automated tests and focused checks

- The commands, prerequisites, coverage, quarantine and report format are in
  the README's "Emulator acceptance suites" section.
- Host checks: `make -C test/astro`, `python3 -m unittest discover -s test/tools -v`,
  `node test/pkjs/companion.test.js`, and (after `make -C test/astro references`)
  `python3 -m unittest discover -s test/emulator -v`.
- Run the complete PR gate locally with `python3 test/emulator/run.py --tier sanity`
  (release and debug, all target platforms). Run the release tier with
  `python3 test/emulator/run.py --tier comprehensive` (release, all platforms).
  Comprehensive also accepts `--mode debug` for triage.
- For fast spot checks, list cases with `python3 test/emulator/run.py --tier comprehensive --list-cases`,
  then select a platform, mode and relevant cases, for example
  `python3 test/emulator/run.py --tier sanity --mode debug --platform emery --case ui-banner`
  or use `--group navigation`. Repeat `--case` or `--group` to select a union;
  quote glob patterns such as `--case 'horizons-00?'`. Use `--pbw path/to/app.pbw`
  with one mode to reuse a build. Focused runs do not replace the full gates.
- Reports persist on success and failure; only failures retain logs/screenshots.
  The existing clock-change quarantine is reported as skipped, not passed.
  GitHub Actions runs each platform/mode on a separate runner in parallel.
- Release store screenshots use `test/emulator/store_screenshots.py`; fixture
  details and the local command are in the README. They run after the GitHub
  Release and gate publishing, using the release PBW.
- On Linux, run `python3 test/emulator/parallel.py --tier sanity --jobs 2`
  for isolated local workers, or pass `--mode`, `--platform`, `--case`, `--group`
  and single-mode `--pbw` for focused checks. It requires `unshare`, `bwrap`,
  `ip` and unprivileged user/network namespaces. Reports are in a new directory
  under `build/emulator-parallel`; workers use private flash and VNC state.
  Limit jobs to available resources. The ordinary serial runner uses shared
  managed VNC; do not run it concurrently with another user's emulator or
  interactive work.

### Headless Environments

If you're running in an environment without a window server (e.g., headless Linux, Docker, CI), you must add `--vnc` to **all commands that interact with the emulator**. This includes app installs, screenshots, button presses, and any `emu-*` commands:

```bash
pebble install --emulator basalt --vnc
pebble screenshot --vnc --scale 6 --no-open screenshot.png
pebble emu-button --emulator basalt --vnc click select
```

The `--vnc` flag enables a VNC-based display backend that doesn't require X11.

## Project Structure

```
src/c/           - C source files for the watchapp
src/pkjs/        - PebbleKitJS files (currently empty)
worker_src/c/    - Worker source files (optional, not present)
resources/       - Images, fonts, and other resources (not present)
```
## Configuration

By default, this project is initialized as a watchface. To make it an app, replace "watchface": true with "watchface": false in package.json.

## Architecture

The application follows the standard Pebble app architecture:

1. **Main Entry Point**: `src/c` - The `main()` function initializes the app and starts the event loop
2. **Window Management**: Single window app with text layer for displaying button press feedback
3. **Event Handling**: Button click handlers registered via `prv_click_config_provider` for UP, DOWN, and SELECT buttons

## SDK Documentation

The full Pebble SDK documentation is available at https://developer.repebble.com.

An index of every page is at https://developer.repebble.com/llms.txt. Use it to discover what's available. Every page also has a Markdown version: append `.md` to any documentation URL to fetch plain Markdown instead of HTML (e.g. `https://developer.repebble.com/guides/events-and-services/buttons.md`). Prefer the `.md` form when reading docs.

Main Categories:
- Tutorials - Step-by-step learning (C watchface tutorial in 5 parts, advanced topics)
- Developer Guides - Comprehensive reference organized by topic

Key Sections:
- App Resources - Images, fonts, vector graphics, 256 resource limit
- User Interfaces - Layer hierarchy, TextLayer, MenuLayer, round vs rectangular displays
- Events & Services - Buttons, accelerometer, compass, health data, background workers
- Communication - Bluetooth AppMessage, PebbleKit JS/Android/iOS integration
- Graphics & Animations - Drawing APIs, property animations, vector graphics
- Debugging - App logs, GDB, common errors and solutions
- Best Practices - Multi-platform support, battery conservation, modular architecture
- Design & Interaction - Glance-first design, one-click actions, platform guidelines
- App Store Publishing - Submission requirements, assets, analytics

Key Entry Points:
- https://developer.repebble.com/tutorials/watchface-tutorial/part1 - C development start
- https://developer.repebble.com/guides/events-and-services/buttons - Button handling
- https://developer.repebble.com/guides/user-interfaces/layers - UI foundations

## Development Best Practices

- Whenever making changes, run `pebble screenshot --scale 6 --no-open screenshot.png` and view the screenshot to make sure it's what the user requested. If not, make more changes until it does what it's supposed to.

## Emulator Button Control

Control emulator buttons programmatically with `pebble emu-button`:

```bash
# Click a button (press and release)
pebble emu-button click select

# Long press (e.g., 2 seconds to exit app)
pebble emu-button click back --duration 2000

# Repeat clicks (e.g., scroll down 5 times)
pebble emu-button click down --repeat 5

# Faster repeat interval
pebble emu-button click up --repeat 3 --interval 100
```

**Actions:**
- `click` - Press then release (use `--duration` for long press)
- `push` - Hold button down (use `release` to let go)
- `release` - Release all buttons

**Buttons:** `back`, `up`, `select`, `down`

**Best Practices:**
- Use `click` for normal navigation and selection
- Use `click --duration 2000` for long press (e.g., back button to exit)
- Use `--repeat` to scroll through menus instead of multiple commands
- After making UI changes, take a screenshot to verify the result

## AI Interaction Guidelines

- When given an image of a watchface to replicate, describe the target watchface in precise detail. Note every visual element present, as well as size, alignment, font weight, spacing, and location.

## AI Code Review Guidelines

- Once you think you've fulfilled the user's request, ask yourself if you see any issues with the current screenshot, and if there are any differences between the screenshot and the reference image or the user's description. If so, fix them.

## Efficient Emulator Testing

- Reuse the preinstalled Pebble CLI and SDK from the Copilot setup environment. Check `command -v pebble` and `pebble sdk list` before installing anything; avoid `sudo` or reinstalling dependencies unless a required tool or library is actually missing.
- Build once for the requested mode, then reuse the running emulator for installs, screenshots, and button input. Builds for different modes overwrite the PBW in `build/`; copy each PBW to a separate temporary path before building the next mode if both must be tested.
- In headless environments, pass `--vnc` to every emulator command. Specify the same `--emulator <platform>` on install, screenshot, logs, and button commands so they connect to the intended emulator.
- Test every platform in `package.json`'s `targetPlatforms`, reusing the existing SDK and build outputs; prioritize visual inspection of round and small-screen captures.
- Capture one screenshot for each materially different UI state and inspect it. Keep logs off unless needed; when checking startup or `APP_LOG`, collect only the relevant output and stop the log stream as soon as it is captured.
- If QEMU starts but Pebble commands report `Connection refused`, check the companion logs for `OSError: [Errno 97] Address family not supported by protocol`. In IPv4-only containers, gevent may choose IPv6 for pypkjs's wildcard listener; use this temporary, untracked `sitecustomize.py` on `PYTHONPATH` for emulator commands:

  ```python
  import socket
  import gevent.baseserver

  original = gevent.baseserver._parse_address

  def parse_address(address):
      family, parsed = original(address)
      if family == socket.AF_INET6 and not parsed[0]:
          return socket.AF_INET, ("0.0.0.0", parsed[1])
      return family, parsed

  gevent.baseserver._parse_address = parse_address
  ```

  Remove the temporary shim after testing; do not modify product code or install additional packages for this environment-only issue.
## Delegating to Subagents

The general delegation policy is account-wide (user-level `~/.claude/CLAUDE.md`).
For this project:

- Keep in the main session, or use a strong model, for work that hinges on the
  astronomy math, RAM and code-size budgets on the 64 KB platforms, or UX
  trade-offs worked out in conversation.
- Good candidates to hand off once specified: multi-platform build/emulator
  verification loops, acceptance-suite runs and triage summaries, and
  repetitive edits across platforms or test fixtures. Point the brief at the
  exact commands in "Verify your work" and the pebble-* skills.
