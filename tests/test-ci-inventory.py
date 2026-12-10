"""Check the configured inventory declaration against the independent report gate."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, os.environ["OBS_CI_SCRIPTS"])
import native_caller

class InventoryContract(unittest.TestCase):
    def test_platform_declarations_match_report_gate(self):
        hook = native_caller.load_hook(ROOT)
        for target, flags in (("linux-x86_64", ["--linux"]),
                              ("windows-x64", []),
                              ("macos-arm64", ["--macos"]),
                              ("macos-x86_64", ["--macos"])):
            with self.subTest(target=target), tempfile.TemporaryDirectory() as tmp:
                names = hook.test_inventory(ROOT, target, "32.2.0")
                self.assertEqual(len(names), len(set(names)))
                report = Path(tmp) / "ctest.xml"
                def check(inventory):
                    suite = ET.Element("testsuite")
                    for name in inventory:
                        ET.SubElement(suite, "testcase", name=name, status="run")
                    ET.ElementTree(suite).write(report)
                    return subprocess.run([sys.executable, str(ROOT / "tests/verify-ci-report.py"),
                                           str(report), "1", *flags], capture_output=True, text=True)
                result = check(names)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertNotEqual(check(names[:-1]).returncode, 0)
                self.assertNotEqual(check(names + ["unexpected-test"]).returncode, 0)

if __name__ == "__main__":
    unittest.main()
