"""Check the Qt configure arguments used for the Guix macOS packages."""
import shutil
import subprocess
import unittest
from pathlib import Path


class DarwinQtTlsTest(unittest.TestCase):
    def test_secure_transport_for_both_macos_architectures(self):
        depends = Path(__file__).resolve().parents[2] / "depends"
        for host in ("arm64-apple-darwin", "x86_64-apple-darwin"):
            with self.subTest(host=host):
                output = subprocess.check_output(
                    [shutil.which("gmake") or "make", "-s", "-C", str(depends),
                     "BUILD=x86_64-pc-linux-gnu", f"HOST={host}", "print-qt_config_opts"],
                    text=True,
                )
                flags = output.split()
                self.assertNotIn("-no-securetransport", flags)
                self.assertIn("-securetransport", flags)
