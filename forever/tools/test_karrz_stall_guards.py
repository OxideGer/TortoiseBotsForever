"""Standalone check of the stall guards and their wiring in the run leader.

Compiles and runs forever/tools/test_karrz_stall_guards.cpp, the same source a developer runs by hand, so the
policy rules and the WalkTo wiring are checked by the tools suite instead of only on demand.

Run: python3 -m unittest forever/tools/test_karrz_stall_guards.py
"""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class KarrzStallGuards(unittest.TestCase):
    def test_rules_and_wiring(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_karrz_stall_guards"
            subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", f"-I{ROOT}",
                 str(ROOT / "forever/tools/test_karrz_stall_guards.cpp"), "-o", str(exe)],
                check=True, capture_output=True, text=True)
            done = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("0 failed", done.stdout)
