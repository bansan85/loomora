#!/usr/bin/env python
"""Guard of tools/common.py: the submodule check that tools/build.py runs before it builds.

Usage:
  python tools/test_submodules.py

gitmodules_paths reads the submodule paths of .gitmodules text (docs/implementation excepted);
unpopulated keeps the paths whose folder is absent or empty; submodule_update_command builds the
git command that fetches them.
Nothing is fetched: the tests only read text, temporary folders and the command.
Standard library only (Python 3.8+).
"""
import tempfile
import unittest
from pathlib import Path

import common

GITMODULES = (
    '[submodule "third_party/catch2"]\n'
    "\tpath = third_party/catch2\n"
    "\turl = https://github.com/catchorg/Catch2.git\n"
    '[submodule "docs/implementation"]\n'
    "\tpath = docs/implementation\n"
    "\turl = ../loomora-docs\n"
    '[submodule "third_party/zlib"]\n'
    "\tpath = third_party/zlib\n"
    "\turl = https://github.com/madler/zlib.git\n"
)


class GitmodulesPathsTest(unittest.TestCase):
    def test_paths_keep_file_order_and_leave_out_docs_implementation(self):
        self.assertEqual(common.gitmodules_paths(GITMODULES),
                         ["third_party/catch2", "third_party/zlib"])

    def test_text_without_path_line_gives_no_path(self):
        self.assertEqual(common.gitmodules_paths('[submodule "third_party/zlib"]\n\turl = zlib.git\n'), [])

    def test_path_line_with_spaces_around_equals_is_parsed(self):
        self.assertEqual(common.gitmodules_paths("  path  =  third_party/zlib  \n"), ["third_party/zlib"])


class UnpopulatedTest(unittest.TestCase):
    def test_returns_empty_and_absent_folders_in_the_given_order(self):
        with tempfile.TemporaryDirectory() as root:
            populated = Path(root, "third_party", "zlib")
            populated.mkdir(parents=True)
            (populated / "zlib.h").write_text("", encoding="utf-8")
            Path(root, "third_party", "catch2").mkdir(parents=True)
            self.assertEqual(
                common.unpopulated(["third_party/zlib", "third_party/clipper2", "third_party/catch2"], root),
                ["third_party/clipper2", "third_party/catch2"])

    def test_empty_list_gives_no_unpopulated_path(self):
        with tempfile.TemporaryDirectory() as root:
            self.assertEqual(common.unpopulated([], root), [])


class SubmoduleUpdateCommandTest(unittest.TestCase):
    def test_command_fetches_the_given_path_last(self):
        self.assertEqual(common.submodule_update_command(["third_party/zlib"]),
                         ["git", "-c", "protocol.file.allow=always", "submodule", "update", "--init",
                          "--", "third_party/zlib"])

    def test_command_keeps_the_separator_for_an_empty_list(self):
        # Callers never pass an empty list: without a path git would update every submodule.
        self.assertEqual(common.submodule_update_command([])[-1], "--")


if __name__ == "__main__":
    unittest.main()
