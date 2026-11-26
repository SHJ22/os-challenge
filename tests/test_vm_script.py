"""Check VM command routing and the source archive without starting Vagrant."""
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class VMScriptTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="os-challenge-vm-script-")
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name)
        for arch in ["arm64", "x86_64"]:
            path = self.folder / "common" / arch
            path.mkdir(parents=True)
            (path / "Vagrantfile").write_text("# test fixture\n")
        tools = self.folder / "bin"
        tools.mkdir()
        fake = tools / "vagrant"
        fake.write_text(f"#!{sys.executable}\n" + """import json, os, pathlib, sys
p = pathlib.Path(os.environ['AUDIT_VM_CAPTURE'])
p.with_suffix('.json').write_text(json.dumps(sys.argv[1:]))
if 'server' in sys.argv:
    p.with_suffix('.tar').write_bytes(sys.stdin.buffer.read())
""")
        fake.chmod(0o700)
        self.environment = os.environ.copy()
        self.environment["PATH"] = str(tools) + os.pathsep + self.environment["PATH"]
        self.environment["OS_CHALLENGE_COMMON"] = str(self.folder / "common")
        self.environment["AUDIT_VM_CAPTURE"] = str(self.folder / "capture")

    def invoke(self, *arguments):
        return subprocess.run(["sh", str(ROOT / "run-vm.sh"), *arguments],
                              cwd=ROOT, env=self.environment, capture_output=True, timeout=15)

    def test_server_transfers_the_active_source_without_host_binaries(self):
        result = self.invoke("server")
        self.assertEqual(result.returncode, 0, result.stderr)
        arguments = json.loads((self.folder / "capture.json").read_text())
        self.assertEqual(arguments[:4], ["ssh", "server", "--no-tty", "-c"])
        archive = (self.folder / "capture.tar").read_bytes()
        with tarfile.open(fileobj=io.BytesIO(archive)) as contents:
            self.assertEqual(contents.extractfile("src/server.c").read(), (ROOT / "src/server.c").read_bytes())
            self.assertFalse(any(name.startswith("tests/artifacts/") for name in contents.getnames()))
            self.assertNotIn("server", contents.getnames())

    def test_all_client_modes_select_the_correct_course_script(self):
        for mode, filename in [("client", "run-client.sh"), ("client-milestone", "run-client-milestone.sh"), ("client-final", "run-client-final.sh")]:
            result = self.invoke(mode)
            self.assertEqual(result.returncode, 0, result.stderr)
            arguments = json.loads((self.folder / "capture.json").read_text())
            self.assertEqual(arguments[:3], ["ssh", "client", "-c"])
            self.assertEqual(arguments[3], "cd /home/vagrant/os-challenge-common && sh " + filename)

    def test_missing_common_directory_has_an_actionable_error(self):
        self.environment["OS_CHALLENGE_COMMON"] = str(self.folder / "missing")
        result = self.invoke("server")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(b"OS_CHALLENGE_COMMON", result.stderr)

    def test_unknown_mode_is_rejected(self):
        result = self.invoke("unknown")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(b"Brug:", result.stderr)
