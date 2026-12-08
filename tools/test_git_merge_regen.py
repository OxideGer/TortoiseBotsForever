#!/usr/bin/env python3
"""Checks .gitattributes' merge handling on a throwaway repository.

Creates a temp repo with the real tools/git-merge-regen.sh, tools/setup-git-merge.sh and
tools/regen-after-merge.sh, installs the driver, and merges two branches that both change
CHANGELOG.md and a generated file. Asserts that:

- CHANGELOG.md keeps both sides (merge=union);
- the generated file is resolved to ours;
- the generated file is recorded in .git/tbf-regen-pending;
- regen-after-merge.sh says there is nothing pending before a merge and refuses to lose a pending list
  it cannot process.

    python3 tools/test_git_merge_regen.py
"""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_TOOLS = Path(__file__).resolve().parent
SCRIPTS = ("git-merge-regen.sh", "setup-git-merge.sh", "regen-after-merge.sh")
GENERATED = "runtime/DecisionCaptureFields.gen.h"
ATTRS = """\
CHANGELOG.md merge=union
%s merge=tbf-regen
""" % GENERATED


class MergeDriverTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="tbf-merge-regen-")
        self.root = Path(self._tmp.name)
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.name", "TBF Test")
        self.git("config", "user.email", "tbf-test@example.invalid")
        (self.root / "tools").mkdir()
        for name in SCRIPTS:
            shutil.copy2(REPO_TOOLS / name, self.root / "tools" / name)
            (self.root / "tools" / name).chmod(0o755)
        (self.root / ".gitattributes").write_text(ATTRS, encoding="utf-8")
        (self.root / "CHANGELOG.md").write_text("# Changelog\n\nbase entry\n", encoding="utf-8")
        (self.root / GENERATED).parent.mkdir(parents=True)
        (self.root / GENERATED).write_text("ours base\n", encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "base")

    def tearDown(self):
        self._tmp.cleanup()

    def git(self, *args, check=True):
        return subprocess.run(
            ["git", *args], cwd=self.root, check=check,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        ).stdout

    def commit_change(self, side):
        with open(self.root / "CHANGELOG.md", "a", encoding="utf-8") as fh:
            fh.write("%s entry\n" % side)
        (self.root / GENERATED).write_text("%s version\n" % side, encoding="utf-8")
        self.git("commit", "-q", "-am", "%s change" % side)

    def pending_path(self):
        return self.root / self.git("rev-parse", "--absolute-git-dir").strip() / "tbf-regen-pending"

    def test_attributes_and_scripts(self):
        self.assertEqual((self.root / ".gitattributes").read_text(encoding="utf-8"), ATTRS)
        for name in SCRIPTS:
            self.assertTrue(os.access(self.root / "tools" / name, os.X_OK), name)

    def test_merge_keeps_changelog_and_generated_file_pending(self):
        self.git("checkout", "-q", "-b", "theirs")
        self.commit_change("theirs")
        self.git("checkout", "-q", "main")
        self.commit_change("ours")

        # No driver configured yet: regen-after-merge.sh must report nothing pending.
        setup = self.git("config", "--get", "merge.tbf-regen.driver", check=False)
        self.assertFalse(setup)

        subprocess.run([str(self.root / "tools" / "setup-git-merge.sh")], cwd=self.root,
                       check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.assertIn("tools/git-merge-regen.sh", self.git("config", "--get", "merge.tbf-regen.driver"))

        # The pending file does not exist before the merge: the regen script must say so and exit 0.
        empty = subprocess.run([str(self.root / "tools" / "regen-after-merge.sh")], cwd=self.root,
                               check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.assertIn("nothing pending", empty.stdout)

        merge = subprocess.run(["git", "merge", "--no-edit", "theirs"], cwd=self.root,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.assertEqual(merge.returncode, 0, merge.stdout)
        self.assertNotIn("CONFLICT", merge.stdout)
        self.assertIn("run tools/regen-after-merge.sh", merge.stdout)

        changelog = (self.root / "CHANGELOG.md").read_text(encoding="utf-8")
        self.assertIn("ours entry", changelog)
        self.assertIn("theirs entry", changelog)

        self.assertEqual((self.root / GENERATED).read_text(encoding="utf-8"), "ours version\n")

        pending = self.pending_path()
        self.assertTrue(pending.is_file())
        self.assertEqual(pending.read_text(encoding="utf-8").splitlines(), [GENERATED])
        # git auto-committed the merge; the resolution is in the commit, nothing is left staged.
        self.assertEqual(self.git("status", "--short"), "")

    def test_regen_keeps_pending_on_failure(self):
        # The temp repo has no generators, so regen-after-merge.sh must fail and keep the list.
        self.git("checkout", "-q", "-b", "theirs")
        self.commit_change("theirs")
        self.git("checkout", "-q", "main")
        self.commit_change("ours")
        subprocess.run([str(self.root / "tools" / "setup-git-merge.sh")], cwd=self.root,
                       check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.git("merge", "--no-edit", "theirs")

        regen = subprocess.run([str(self.root / "tools" / "regen-after-merge.sh")], cwd=self.root,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.assertNotEqual(regen.returncode, 0)
        self.assertIn("is kept", regen.stdout)
        self.assertTrue(self.pending_path().is_file())


if __name__ == "__main__":
    unittest.main()
