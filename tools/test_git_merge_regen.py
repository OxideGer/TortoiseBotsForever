#!/usr/bin/env python3
"""Checks .gitattributes' merge handling on throwaway repositories.

Copies the real .gitattributes and the merge tools into a temp repo, installs the driver, and merges
branches that both change the files under test. Asserts that:

- CHANGELOG.md keeps both sides (merge=union);
- a generated file (merge=tbf-regen) is resolved to ours, recorded in .git/tbf-regen-pending, and that
  list lives in the worktree that merged;
- forever/data/run-knobs-139.tsv, which carries authored rows, still merges three-way and keeps edits
  from both sides;
- regen-after-merge.sh reports an empty list, and keeps the list when regeneration fails.

    python3 tools/test_git_merge_regen.py
"""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
SCRIPTS = ("git-merge-regen.sh", "setup-git-merge.sh", "regen-after-merge.sh")
GENERATED = "runtime/DecisionCaptureFields.gen.h"
KNOBS = "forever/data/run-knobs-139.tsv"
FILES = {
    "CHANGELOG.md": "# Changelog\n\nbase entry\n",
    GENERATED: "ours base\n",
    "docs/server/config-keys.md": "base keys\n",
    "forever/conf/aiplayerbot.conf.dist": "base conf\n",
    KNOBS: "alpha\tnote A\nbravo\tnote B\ncharlie\tnote C\ndelta\tnote D\n"
           "echo\tnote E\nfoxtrot\tnote F\ngolf\tnote G\nhotel\tnote H\n",
}


class MergeDriverTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="tbf-merge-regen-")
        self.root = Path(self._tmp.name)
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.name", "TBF Test")
        self.git("config", "user.email", "tbf-test@example.invalid")
        (self.root / "tools").mkdir()
        for name in SCRIPTS:
            shutil.copy2(REPO_ROOT / "tools" / name, self.root / "tools" / name)
            (self.root / "tools" / name).chmod(0o755)
        shutil.copy2(REPO_ROOT / ".gitattributes", self.root / ".gitattributes")
        for name, text in FILES.items():
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "base")

    def tearDown(self):
        self._tmp.cleanup()

    def git(self, *args, check=True, cwd=None):
        return subprocess.run(
            ["git", *args], cwd=cwd or self.root, check=check,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        ).stdout

    def run_script(self, name, cwd=None, check=True):
        return subprocess.run(
            [str((cwd or self.root) / "tools" / name)], cwd=cwd or self.root, check=check,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        )

    def commit_change(self, side):
        with open(self.root / "CHANGELOG.md", "a", encoding="utf-8") as fh:
            fh.write("%s entry\n" % side)
        (self.root / GENERATED).write_text("%s version\n" % side, encoding="utf-8")
        self.git("commit", "-q", "-am", "%s change" % side)

    def pending_path(self, git_dir):
        return Path(git_dir) / "tbf-regen-pending"

    def git_dir(self, cwd=None):
        return self.git("rev-parse", "--absolute-git-dir", cwd=cwd).strip()

    def test_attributes_and_scripts(self):
        self.assertEqual((self.root / ".gitattributes").read_text(encoding="utf-8"),
                         (REPO_ROOT / ".gitattributes").read_text(encoding="utf-8"))
        for name in SCRIPTS:
            self.assertTrue(os.access(self.root / "tools" / name, os.X_OK), name)

    def test_merge_keeps_changelog_and_generated_file_pending(self):
        self.git("checkout", "-q", "-b", "theirs")
        self.commit_change("theirs")
        self.git("checkout", "-q", "main")
        self.commit_change("ours")

        self.assertNotIn("tools/git-merge-regen.sh",
                         self.git("config", "--get", "merge.tbf-regen.driver", check=False))

        empty = self.run_script("regen-after-merge.sh")
        self.assertIn("nothing pending", empty.stdout)

        self.run_script("setup-git-merge.sh")
        self.assertIn("tools/git-merge-regen.sh",
                      self.git("config", "--get", "merge.tbf-regen.driver"))

        merge = subprocess.run(["git", "merge", "--no-edit", "theirs"], cwd=self.root,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.assertEqual(merge.returncode, 0, merge.stdout)
        self.assertNotIn("CONFLICT", merge.stdout)
        self.assertIn("run tools/regen-after-merge.sh", merge.stdout)

        changelog = (self.root / "CHANGELOG.md").read_text(encoding="utf-8")
        self.assertIn("ours entry", changelog)
        self.assertIn("theirs entry", changelog)

        self.assertEqual((self.root / GENERATED).read_text(encoding="utf-8"), "ours version\n")

        pending = self.pending_path(self.git_dir())
        self.assertTrue(pending.is_file())
        self.assertEqual(pending.read_text(encoding="utf-8").splitlines(), [GENERATED])
        # git auto-committed the merge; the resolution is in the commit, nothing is left staged.
        self.assertEqual(self.git("status", "--short"), "")

    def test_run_knobs_merges_normally(self):
        self.git("checkout", "-q", "-b", "theirs")
        (self.root / KNOBS).write_text(
            "alpha\tnote A\nbravo\tnote B\ncharlie\tnote C\ndelta\tnote D\n"
            "echo\tnote E\nfoxtrot\tnote F\ngolf\tnote G\ntheirs hotel note\n",
            encoding="utf-8")
        self.git("commit", "-q", "-am", "theirs knobs")
        self.git("checkout", "-q", "main")
        (self.root / KNOBS).write_text(
            "ours alpha note\nbravo\tnote B\ncharlie\tnote C\ndelta\tnote D\n"
            "echo\tnote E\nfoxtrot\tnote F\ngolf\tnote G\nhotel\tnote H\n",
            encoding="utf-8")
        self.git("commit", "-q", "-am", "ours knobs")

        self.run_script("setup-git-merge.sh")
        merge = subprocess.run(["git", "merge", "--no-edit", "theirs"], cwd=self.root,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.assertEqual(merge.returncode, 0, merge.stdout)
        self.assertNotIn("CONFLICT", merge.stdout)

        knobs = (self.root / KNOBS).read_text(encoding="utf-8")
        self.assertIn("ours alpha note", knobs)
        self.assertIn("theirs hotel note", knobs)
        pending = self.pending_path(self.git_dir())
        self.assertFalse(pending.exists() and KNOBS in pending.read_text(encoding="utf-8"))

    def test_linked_worktree_pending_is_per_worktree(self):
        self.git("checkout", "-q", "-b", "left")
        self.commit_change("left")
        self.git("checkout", "-q", "-b", "right", "main")
        self.commit_change("right")

        linked = Path(tempfile.mkdtemp(prefix="tbf-merge-regen-linked-"))
        self.addCleanup(shutil.rmtree, str(linked), ignore_errors=True)
        self.git("worktree", "add", "-q", str(linked), "left")

        self.run_script("setup-git-merge.sh", cwd=linked)
        merge = subprocess.run(["git", "merge", "--no-edit", "right"], cwd=linked,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.assertEqual(merge.returncode, 0, merge.stdout)

        linked_git_dir = self.git_dir(cwd=linked)
        self.assertNotEqual(Path(linked_git_dir), Path(self.git_dir()))
        self.assertEqual(self.pending_path(linked_git_dir).read_text(encoding="utf-8").splitlines(),
                         [GENERATED])
        self.assertFalse(self.pending_path(self.git_dir()).exists())
        self.assertEqual((linked / GENERATED).read_text(encoding="utf-8"), "left version\n")

    def test_regen_keeps_pending_on_failure(self):
        # The temp repo has no generators, so regen-after-merge.sh must fail and keep the list.
        self.git("checkout", "-q", "-b", "theirs")
        self.commit_change("theirs")
        self.git("checkout", "-q", "main")
        self.commit_change("ours")
        self.run_script("setup-git-merge.sh")
        self.git("merge", "--no-edit", "theirs")

        regen = self.run_script("regen-after-merge.sh", check=False)
        self.assertNotEqual(regen.returncode, 0)
        self.assertIn("is kept", regen.stdout)
        self.assertTrue(self.pending_path(self.git_dir()).is_file())


if __name__ == "__main__":
    unittest.main()
