"""Wiring pins for Blast Wave's crowd-control interlock (#210).

CastBlastWaveAction bursts in a 10-yard circle around the mage, so its isUseful
forces the shared breakable-CC scan (CcGuard::BreakableCcNear: the "possible
targets no los" list, where a sheeped or sapped mob sits because it attacks
nobody) onto that circle. A protected enemy inside the burst holds the cast; a
clear area still casts.

The scan's behaviour is proved by tools/test_cc_area_guard_policy.cpp, compiled
and run here; the pins keep the action and the scan wired together.

Run:
  python3 -m unittest forever/tools/test_210_mage_blast_wave_cc_wiring.py
"""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TVAL_H = (ROOT / "ai/playerbot/strategy/values/TargetValue.h").read_text()
TVAL_CPP = (ROOT / "ai/playerbot/strategy/values/TargetValue.cpp").read_text()
MAGE = (ROOT / "ai/playerbot/strategy/mage/MageActions.h").read_text()
SCAN_CPP = ROOT / "tools/test_cc_area_guard_policy.cpp"


def blast_wave_body(mage):
    start = mage.index("class CastBlastWaveAction")
    return mage[start:mage.index("};", start)]


def breakable_cc_near_body(tval_cpp):
    start = tval_cpp.index("bool CcGuard::BreakableCcNear(WorldObject* center, float radius)")
    return tval_cpp[start:tval_cpp.index("bool CcGuard::IgnoredMobNear", start)]


def check_wiring(tval_h, tval_cpp, mage):
    if "bool BreakableCcNear(WorldObject* center, float radius);" not in tval_h:
        raise AssertionError("TargetValue.h must declare CcGuard::BreakableCcNear(center, radius)")
    override = breakable_cc_near_body(tval_cpp)
    if "BreakableCcNear(center->GetPositionX()" not in override:
        raise AssertionError("the centre/radius overload must read the coords/map/radius scan")
    if '"possible targets no los"' not in tval_cpp or "AnyBreakableCcInArea" not in tval_cpp:
        raise AssertionError("the scan must read the crowd-controlled sight list")
    body = blast_wave_body(mage)
    if "CastMeleeAoeSpellAction::isUseful()" not in body:
        raise AssertionError("CastBlastWaveAction::isUseful must keep the base range gate")
    if "ccGuard.BreakableCcNear(bot, radius)" not in body:
        raise AssertionError("CastBlastWaveAction::isUseful must veto on breakable CC in the burst")


class BlastWaveCcWiring(unittest.TestCase):
    def test_scan_blocks_sheep_or_sap_and_allows_clear_area(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_cc_area_guard_policy"
            subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra",
                            str(SCAN_CPP), "-o", str(exe)],
                           check=True, capture_output=True, text=True)
            subprocess.run([str(exe)], check=True, capture_output=True, text=True)

    def test_wiring_intact(self):
        check_wiring(TVAL_H, TVAL_CPP, MAGE)

    def test_mutations_fail(self):
        with self.assertRaises(AssertionError):
            check_wiring(TVAL_H.replace("bool BreakableCcNear(WorldObject* center, float radius);", ""),
                         TVAL_CPP, MAGE)
        with self.assertRaises(AssertionError):
            check_wiring(TVAL_H, TVAL_CPP,
                         MAGE.replace("return !ccGuard.BreakableCcNear(bot, radius);", "return true;"))
        with self.assertRaises(AssertionError):
            check_wiring(TVAL_H, TVAL_CPP.replace("BreakableCcNear(center->GetPositionX()", "BreakableCcNear(bot->GetPositionX()"),
                         MAGE)


if __name__ == "__main__":
    unittest.main()
