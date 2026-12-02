"""Release workflow permissions and key lifetime regressions."""
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

WORKFLOW = (Path(__file__).resolve().parents[2] / ".github/workflows/release.yml").read_text()


class ReleasePermissionsTest(unittest.TestCase):
    def test_only_publisher_has_write_access(self):
        self.assertRegex(WORKFLOW, r"(?m)^permissions:\n  contents: read$")
        self.assertEqual(WORKFLOW.count("contents: write"), 1)
        self.assertIn("contents: write", WORKFLOW.split("  release:\n", 1)[1])
        for checkout in re.finditer(r"uses: actions/checkout@[^\n]+((?:\n {8,}[^\n]+)*)", WORKFLOW):
            self.assertIn("persist-credentials: false", checkout[1])

    def test_signing_key_lifetime(self):
        step = WORKFLOW.split("      - name: Sign releases manifest", 1)[1].split("      - name:", 1)[0]
        self.assertNotIn("/tmp/releases-sign.pem", step)
        self.assertIn("mktemp", step)
        self.assertLess(step.index("trap "), step.index("printf "))
        self.assertIn(" EXIT", step)


    @unittest.skipUnless(os.name == "posix", "release signing runs on Linux")
    def test_key_is_private_and_removed_on_success_and_failure(self):
        step = WORKFLOW.split("      - name: Sign releases manifest", 1)[1].split("      - name:", 1)[0]
        script = step.split("        run: |\n", 1)[1]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            stub = root / "python3"
            stub.write_text(f"#!{sys.executable}\n"
                            "import os, pathlib, stat, sys\n"
                            "key = pathlib.Path(sys.argv[-1])\n"
                            "assert stat.S_IMODE(key.stat().st_mode) == 0o600\n"
                            "assert key.read_text() == 'unit-test-fixture\\n'\n"
                            "assert 'RELEASES_MANIFEST_SIGNING_KEY' not in os.environ\n"
                            "sys.exit(int(os.environ['SIGN_STATUS']))\n")
            stub.chmod(0o700)
            for status in (0, 23):
                env = {**os.environ, "PATH": tmp + os.pathsep + os.environ["PATH"], "RUNNER_TEMP": tmp,
                       "RELEASES_MANIFEST_SIGNING_KEY": "unit-test-fixture", "SIGN_STATUS": str(status)}
                result = subprocess.run(["bash", "-e", "-c", script], env=env, cwd=tmp, capture_output=True)
                self.assertEqual(result.returncode, status)
                self.assertEqual(list(root.glob("releases-sign.*")), [])
