"""Check the Qt TLS backends selected for release builds."""
import shutil
import subprocess
import unittest
from pathlib import Path


class QtTlsTest(unittest.TestCase):
    def depends_variables(self, host, *names):
        output = subprocess.check_output(
            [shutil.which("gmake") or "make", "-s", "--no-print-directory", "-C",
             str(Path(__file__).resolve().parents[2] / "depends"),
             "BUILD=x86_64-pc-linux-gnu", f"HOST={host}", *(f"print-{name}" for name in names)],
            text=True,
        )
        variables = dict(line.split("=", 1) for line in output.splitlines())
        return {name: variables[name].split() for name in names}

    def test_secure_transport_for_both_macos_architectures(self):
        for host in ("arm64-apple-darwin", "x86_64-apple-darwin"):
            with self.subTest(host=host):
                flags = self.depends_variables(host, "qt_config_opts")["qt_config_opts"]
                self.assertNotIn("-no-securetransport", flags)
                self.assertIn("-securetransport", flags)

    def test_linked_openssl_for_linux_release_architectures(self):
        for host in ("x86_64-linux-gnu", "aarch64-linux-gnu"):
            with self.subTest(host=host):
                config = self.depends_variables(host, "qt_config_opts", "qt_all_dependencies", "all_packages")
                flags = config["qt_config_opts"]
                self.assertIn("-openssl-linked", flags)
                self.assertNotIn("-no-openssl", flags)
                self.assertIn("openssl", config["qt_all_dependencies"])
                self.assertIn("openssl", config["all_packages"])
