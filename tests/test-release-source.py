"""Verify source export against the committed build and licensing inputs."""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, os.environ["OBS_CI_SCRIPTS"])
spec = importlib.util.spec_from_file_location("hook", ROOT / ".github/scripts/ci-native.py")
hook = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hook)

class SourceExport(unittest.TestCase):
    def test_committed_source_boundary(self):
        expected = {}
        for entry in subprocess.check_output(["git", "-C", str(ROOT), "ls-tree", "-rz", "HEAD"]).split(b"\0"):
            if not entry:
                continue
            meta, name = entry.split(b"\t", 1)
            name = name.decode()
            if set(name.split("/")) & {".agents", ".meristem", "AGENTS.md", "ACTIVE_WORK.md"}:
                continue
            mode, kind, oid = meta.decode().split()
            self.assertEqual(kind, "blob")
            self.assertIn(mode, {"100644", "100755"})
            expected[name] = (mode, oid)
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "source.tar.gz"
            hook.source_export(ROOT, archive, "hyperdsp")
            with tarfile.open(archive) as source:
                members = {}
                for item in source:
                    self.assertTrue(item.isdir() or item.isfile())
                    if item.isfile():
                        self.assertTrue(item.name.startswith("hyperdsp/"))
                        name = item.name.removeprefix("hyperdsp/")
                        self.assertNotIn(name, members)
                        members[name] = item
                self.assertEqual(set(members), set(expected))
                for name, item in members.items():
                    mode, oid = expected[name]
                    self.assertEqual(source.extractfile(item).read(), subprocess.check_output(["git", "-C", str(ROOT), "cat-file", "blob", oid]), name)
                    self.assertEqual(bool(item.mode & 0o111), mode == "100755", name)
                self.assertIn("LICENSE", members)
                self.assertIn("third_party/opus/opus-1.6.1.tar.gz", members)

if __name__ == "__main__":
    unittest.main()
