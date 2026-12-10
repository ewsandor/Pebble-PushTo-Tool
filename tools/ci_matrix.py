#!/usr/bin/env python3
"""Choose which emulator suites a Build workflow run tests.

Pull requests, merge queues and pushes run the full sanity gate; release tags
also run every comprehensive group. A manual run (workflow_dispatch) is a tool:
its inputs pick sanity platforms and modes, and comprehensive groups. It never
releases or publishes.

Reads EVENT, REF_TYPE and the dispatch inputs SANITY, SANITY_MODES,
COMPREHENSIVE_GROUPS and PLATFORMS from the environment, and prints
GitHub Actions output lines (key=value).
"""

import ast
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
MODES = ("release", "debug")


def runner_groups():
    """The comprehensive groups, read from test/emulator/run.py's GROUPS."""
    tree = ast.parse((ROOT / "test/emulator/run.py").read_text(encoding="utf-8"))
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(
                isinstance(target, ast.Name) and target.id == "GROUPS" for target in node.targets):
            return list(ast.literal_eval(node.value))
    raise SystemExit("GROUPS not found in test/emulator/run.py")


def target_platforms():
    package = json.loads((ROOT / "package.json").read_text(encoding="utf-8"))
    return list(package["pebble"]["targetPlatforms"])


def pick(text, allowed, name):
    """Parse a comma/space separated list; empty or 'all' means every allowed value."""
    items = [item for item in text.replace(",", " ").split() if item]
    if not items or items == ["all"]:
        return list(allowed)
    unknown = [item for item in items if item not in allowed]
    if unknown:
        raise SystemExit(f"Unknown {name}: {', '.join(unknown)} (choose from {', '.join(allowed)})")
    return [item for item in allowed if item in items]


def select(env, platforms, groups):
    event = env.get("EVENT", "")
    if event != "workflow_dispatch":
        tag = event == "push" and env.get("REF_TYPE") == "tag"
        return {"run_sanity": True,
                "sanity_platforms": platforms, "sanity_modes": list(MODES),
                "run_comprehensive": tag,
                "comprehensive_platforms": platforms, "comprehensive_groups": groups}

    chosen = pick(env.get("PLATFORMS", ""), platforms, "platform")
    modes = pick(env.get("SANITY_MODES", ""), list(MODES), "mode")
    run_sanity = env.get("SANITY", "true").strip().lower() != "false"
    group_text = env.get("COMPREHENSIVE_GROUPS", "").strip()
    comprehensive = pick(group_text, groups, "group") if group_text else []
    return {"run_sanity": run_sanity,
            "sanity_platforms": chosen, "sanity_modes": modes,
            "run_comprehensive": bool(comprehensive),
            "comprehensive_platforms": chosen,
            "comprehensive_groups": comprehensive or groups}


def main():
    selection = select(os.environ, target_platforms(), runner_groups())
    for key, value in selection.items():
        text = json.dumps(value) if isinstance(value, list) else str(value).lower()
        print(f"{key}={text}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
