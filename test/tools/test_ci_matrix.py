import json
import os
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import ci_matrix  # noqa: E402

PLATFORMS = ["basalt", "chalk", "diorite", "emery", "flint", "gabbro"]
GROUPS = ["pointing", "clock", "navigation", "weather", "display", "filters"]


class CiMatrixTest(unittest.TestCase):
    def select(self, **env):
        return ci_matrix.select(env, PLATFORMS, GROUPS)

    def test_reads_runner_groups_and_package_platforms(self):
        self.assertEqual(ci_matrix.runner_groups(), GROUPS)
        self.assertEqual(ci_matrix.target_platforms(), PLATFORMS)

    def test_gate_events_run_full_sanity_and_tags_add_comprehensive(self):
        for event, ref_type, comprehensive in (("pull_request", "branch", False),
                                               ("merge_group", "branch", False),
                                               ("push", "branch", False),
                                               ("push", "tag", True)):
            with self.subTest(event=event, ref_type=ref_type):
                # Dispatch inputs are ignored outside manual runs.
                result = self.select(EVENT=event, REF_TYPE=ref_type, SANITY="false",
                                     PLATFORMS="emery", COMPREHENSIVE_GROUPS="clock")
                self.assertTrue(result["run_sanity"])
                self.assertEqual(result["sanity_platforms"], PLATFORMS)
                self.assertEqual(result["sanity_modes"], ["release", "debug"])
                self.assertEqual(result["run_comprehensive"], comprehensive)
                self.assertEqual(result["comprehensive_platforms"], PLATFORMS)
                self.assertEqual(result["comprehensive_groups"], GROUPS)

    def test_default_dispatch_is_the_full_sanity_tier_only(self):
        result = self.select(EVENT="workflow_dispatch", SANITY="true")
        self.assertTrue(result["run_sanity"])
        self.assertEqual(result["sanity_platforms"], PLATFORMS)
        self.assertEqual(result["sanity_modes"], ["release", "debug"])
        self.assertFalse(result["run_comprehensive"])

    def test_dispatch_selects_groups_platforms_and_modes(self):
        result = self.select(EVENT="workflow_dispatch", SANITY="false",
                             COMPREHENSIVE_GROUPS="clock, pointing", PLATFORMS="flint,emery",
                             SANITY_MODES="debug")
        self.assertFalse(result["run_sanity"])
        self.assertTrue(result["run_comprehensive"])
        # Order follows the canonical lists, not the input.
        self.assertEqual(result["comprehensive_groups"], ["pointing", "clock"])
        self.assertEqual(result["comprehensive_platforms"], ["emery", "flint"])
        self.assertEqual(result["sanity_platforms"], ["emery", "flint"])
        self.assertEqual(result["sanity_modes"], ["debug"])
        everything = self.select(EVENT="workflow_dispatch", COMPREHENSIVE_GROUPS="all")
        self.assertEqual(everything["comprehensive_groups"], GROUPS)

    def test_dispatch_rejects_unknown_names(self):
        for env in ({"PLATFORMS": "aplite"}, {"COMPREHENSIVE_GROUPS": "clocks"},
                    {"SANITY_MODES": "profile"}):
            with self.subTest(env=env), self.assertRaises(SystemExit) as raised:
                self.select(EVENT="workflow_dispatch", **env)
            self.assertIn("Unknown", str(raised.exception))

    def test_script_prints_github_outputs(self):
        env = dict(os.environ, EVENT="workflow_dispatch", SANITY="false",
                   COMPREHENSIVE_GROUPS="weather", PLATFORMS="gabbro")
        process = subprocess.run([sys.executable, str(ROOT / "tools/ci_matrix.py")], env=env,
                                 capture_output=True, text=True, check=True)
        outputs = dict(line.split("=", 1) for line in process.stdout.splitlines())
        self.assertEqual(outputs["run_sanity"], "false")
        self.assertEqual(outputs["run_comprehensive"], "true")
        self.assertEqual(json.loads(outputs["comprehensive_groups"]), ["weather"])
        self.assertEqual(json.loads(outputs["comprehensive_platforms"]), ["gabbro"])


if __name__ == "__main__":
    unittest.main()
