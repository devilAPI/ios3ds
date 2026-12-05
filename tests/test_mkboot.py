"""Tests for mkboot's staging-version guard (issue #1, re-log 164).

`make sdimg IOS=2.2.1` with a 4.2.1 staging tree used to build a 4.2.1 card
that the caller believed was 2.2.1; the boot log then named the wrong iOS.
fwprep writes the identity into manifest.json, so mkboot can refuse the mix.
"""
import json
import os
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "scripts"))

import mkboot  # noqa: E402


def manifest(path, product="iPod2,1", build="8C148"):
    with open(os.path.join(path, "manifest.json"), "w") as f:
        json.dump({"source": {"product": product, "build": build}}, f)


class StagingGuard(unittest.TestCase):
    def test_matching_build_is_accepted(self):
        with tempfile.TemporaryDirectory() as td:
            manifest(td, build="8C148")
            mkboot.check_staging(td, "4.2.1")

    def test_other_version_is_refused(self):
        with tempfile.TemporaryDirectory() as td:
            manifest(td, build="8C148")
            with self.assertRaises(SystemExit) as cm:
                mkboot.check_staging(td, "2.2.1")
            msg = str(cm.exception)
            self.assertIn("holds iPod2,1 8C148, not iOS 2.2.1", msg)
            self.assertIn("IOS3DS_ALLOW_MIXED_STAGING=1", msg)

    def test_override_allows_bring_up(self):
        with tempfile.TemporaryDirectory() as td:
            manifest(td, build="8C148")
            mkboot.check_staging(td, "2.2.1", allow_mixed=True)

    def test_missing_manifest_is_an_old_staging(self):
        with tempfile.TemporaryDirectory() as td:
            mkboot.check_staging(td, "2.2.1")

    def test_broken_manifest_is_reported(self):
        with tempfile.TemporaryDirectory() as td:
            with open(os.path.join(td, "manifest.json"), "w") as f:
                f.write("{not json")
            with self.assertRaises(SystemExit) as cm:
                mkboot.check_staging(td, "4.2.1")
            self.assertIn("cannot read", str(cm.exception))

    def test_non_object_source_is_reported(self):
        with tempfile.TemporaryDirectory() as td:
            with open(os.path.join(td, "manifest.json"), "w") as f:
                json.dump({"source": []}, f)
            with self.assertRaises(SystemExit) as cm:
                mkboot.check_staging(td, "4.2.1")
            self.assertIn("not an object", str(cm.exception))

    def test_non_object_manifest_is_reported(self):
        with tempfile.TemporaryDirectory() as td:
            with open(os.path.join(td, "manifest.json"), "w") as f:
                json.dump([], f)
            with self.assertRaises(SystemExit) as cm:
                mkboot.check_staging(td, "4.2.1")
            self.assertIn("cannot read", str(cm.exception))


if __name__ == "__main__":
    unittest.main()
