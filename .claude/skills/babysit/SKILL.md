---
name: babysit
description: PushTo Tool facts for following up on an open pull request — CI results, flaky emulator jobs, small review comments, merge. Use when a PR activity event wakes a session, or when asked to babysit, watch or steward a PR. Adds project facts to the generic babysit procedure.
---

# Babysitting a PushTo Tool PR: project facts

If your agent has a generic PR-babysitting workflow (in Claude Code with the user's plugin:
`workflow:babysit`), follow it; this file only supplies the project facts. Without
one: act on each event briefly, re-run failed jobs at most once per commit when every
failure matches a signature below, fix only typo- or wording-level review comments,
and hand everything else back to the user. Never merge, approve, force-push or skip a test.

## CI

- Workflow `.github/workflows/build.yml`. On a PR it runs `build` (release and debug,
  libm and heap checks), `host-tests`, `sanity-emulator` (release + debug × six
  platforms) and the summary check `sanity`, which is the required one.
- Failed jobs are re-run with
  `gh api -X POST repos/ewsandor/Pebble-PushTo-Tool/actions/runs/<run_id>/rerun-failed-jobs`.
- Emulator jobs upload `sanity-<mode>-<platform>` artifacts with `report.json`
  (`diagnostics.verdict`) and `console.log` for failures.

## Signatures that justify one re-run

- Emulator startup: `diagnostics.verdict` is an emulator reset, "Safely rebooted due to
  Event Queue Full", `[Errno 111] Connection refused` or
  `Emulator log connection exited unexpectedly` before the app started.
- A firmware watchdog or timer-task stall reset on a platform where the same signature
  also appears on `main` (have the CI triage worker compare).
- Runner or network infrastructure: package mirror 4xx/5xx during setup, runner lost,
  job cancelled by the runner.

Anything else, a host-test or build failure, or the same emulator case failing twice on
one commit, needs a real look: escalate.

## Quick checks before pushing a trivial fix

- Wording, comments or docs only: no build needed; for `src/c` text, `pebble build`.
- Code changed at all: not trivial, escalate.
- Text shown on the watch (`src/c`, l10n): also `python3 -m unittest
  test/tools/test_log_messages.py` if a log message changed, and note that the visual
  check on round and small screens is still owed.

## Merge

PR bodies should say `Closes #<issue>`. After the merge, check the issue closed.
