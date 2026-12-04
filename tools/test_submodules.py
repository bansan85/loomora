#!/usr/bin/env python
"""Guard of tools/common.py: the submodule check that tools/build.py runs before it builds.

Usage:
  python tools/test_submodules.py

parse_submodule_status keeps the submodules that `git submodule status` reports as not checked out
(docs/implementation excepted); submodule_update_command builds the git command that fetches them.
Nothing is fetched: the tests only read the text and the command.
Standard library only (Python 3.8+).
"""
import unittest

import common

SHA = "0123456789abcdef0123456789abcdef01234567"


class ParseSubmoduleStatusTest(unittest.TestCase):
    def test_uninitialised_submodule_is_listed(self):
        self.assertEqual(common.parse_submodule_status("-%s third_party/zlib" % SHA),
                         ["third_party/zlib"])

    def test_initialised_submodule_is_not_listed(self):
        self.assertEqual(common.parse_submodule_status(" %s third_party/zlib (v1.3)" % SHA), [])

    def test_modified_submodule_is_not_listed(self):
        self.assertEqual(common.parse_submodule_status("+%s third_party/zlib (heads/x)" % SHA), [])

    def test_docs_implementation_is_not_listed_when_missing(self):
        self.assertEqual(common.parse_submodule_status("-%s docs/implementation" % SHA), [])

    def test_empty_output_lists_nothing(self):
        self.assertEqual(common.parse_submodule_status(""), [])

    def test_missing_paths_keep_their_order(self):
        text = "\n".join([
            " %s third_party/catch2 (v3.0.1)" % SHA,
            "-%s third_party/zlib" % SHA,
            "+%s third_party/rapidjson (heads/x)" % SHA,
            "-%s docs/implementation" % SHA,
            "-%s third_party/clipper2" % SHA,
        ]) + "\n"
        self.assertEqual(common.parse_submodule_status(text),
                         ["third_party/zlib", "third_party/clipper2"])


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
