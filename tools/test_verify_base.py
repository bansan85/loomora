#!/usr/bin/env python
"""Guard of tools/verify.py: --changed compares with the branch the checked-out branch was cut from.

Usage:
  python tools/test_verify_base.py

verify.base_branch() finds that branch from the repository it runs in, whether it is the main repository
or a linked worktree: master, or a feature branch when the branch was cut from one, whichever is the
closest. No branch name is fixed in the script. Each case builds a small repository in a temporary folder.
Standard library only (Python 3.8+).
"""
import os
import shutil
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path

import verify

ENV = dict(os.environ, GIT_AUTHOR_NAME="test", GIT_AUTHOR_EMAIL="test@example.invalid",
           GIT_COMMITTER_NAME="test", GIT_COMMITTER_EMAIL="test@example.invalid")


def git(repo, *args):
    subprocess.run(["git", "-C", str(repo)] + list(args), check=True, env=ENV,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def commit(repo, name):
    (Path(repo) / (name + ".txt")).write_text(name, encoding="utf-8")
    git(repo, "add", name + ".txt")
    git(repo, "commit", "-q", "-m", name)


def remove_tree(path):
    def retry(func, failed, _exc):  # git makes its object files read-only on Windows
        os.chmod(failed, stat.S_IWRITE)
        func(failed)
    shutil.rmtree(str(path), onerror=retry)


class BaseBranchTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp(prefix="verify-base-"))
        self.repo = self.dir / "repo"
        self.repo.mkdir()
        git(self.repo, "init", "-q")
        git(self.repo, "symbolic-ref", "HEAD", "refs/heads/master")
        commit(self.repo, "c1")
        self.saved_root = verify.ROOT
        verify.ROOT = self.repo

    def tearDown(self):
        verify.ROOT = self.saved_root
        remove_tree(self.dir)

    def test_branch_cut_from_master(self):
        git(self.repo, "checkout", "-q", "-b", "fix")
        commit(self.repo, "c2")
        self.assertEqual(verify.base_branch(), "master")

    def test_branch_cut_from_a_feature_branch(self):
        git(self.repo, "checkout", "-q", "-b", "feat")
        commit(self.repo, "c2")
        git(self.repo, "checkout", "-q", "-b", "fix")
        commit(self.repo, "c3")
        self.assertEqual(verify.base_branch(), "feat")

    def test_master_merged_into_the_branch_stays_the_base(self):
        git(self.repo, "checkout", "-q", "-b", "feat")
        commit(self.repo, "c2")
        git(self.repo, "checkout", "-q", "master")
        commit(self.repo, "c3")
        git(self.repo, "checkout", "-q", "-b", "fix", "feat")
        commit(self.repo, "c4")
        git(self.repo, "merge", "-q", "--no-edit", "master")
        self.assertEqual(verify.base_branch(), "master")

    def test_on_master_there_is_no_base_branch(self):
        git(self.repo, "checkout", "-q", "-b", "fix")
        commit(self.repo, "c2")
        git(self.repo, "checkout", "-q", "master")
        self.assertEqual(verify.base_branch(), "HEAD")

    def test_linked_worktree_finds_the_branch_it_was_cut_from(self):
        git(self.repo, "checkout", "-q", "-b", "feat")
        commit(self.repo, "c2")
        git(self.repo, "checkout", "-q", "master")
        worktree = self.dir / "wt"
        git(self.repo, "worktree", "add", "-q", "-b", "fix", str(worktree), "feat")
        commit(worktree, "c3")
        verify.ROOT = worktree
        self.assertEqual(verify.base_branch(), "feat")


if __name__ == "__main__":
    unittest.main()
