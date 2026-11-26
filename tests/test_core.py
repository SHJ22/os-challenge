"""Compile and execute the native concurrency/capacity/IO checks."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class NativeCoreTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory(prefix="os-challenge-core-")
        cls.addClassCleanup(temporary.cleanup)
        cls.binary = Path(temporary.name) / "checks"
        subprocess.run([
            "cc", "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
            "-O2", "-pthread", "-Isrc", "tests/core_checks.c", "src/Hash.c",
            "src/Cache.c", "src/solver.c", "-o", str(cls.binary),
        ], cwd=ROOT, check=True)
        cls.startup = Path(temporary.name) / "startup"
        subprocess.run([
            "cc", "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
            "-O2", "-pthread", "-Isrc", "tests/startup_failures.c", "src/Hash.c",
            "src/Cache.c", "src/solver.c", "-o", str(cls.startup),
        ], cwd=ROOT, check=True)

    def test_cache_collisions_concurrency_and_full_capacity(self):
        subprocess.run([str(self.binary), "cache"], check=True, timeout=30)

    def test_priority_fifo_aging_and_concurrent_queue(self):
        subprocess.run([str(self.binary), "queue"], check=True, timeout=15)

    def test_partial_io_and_request_deadlines(self):
        subprocess.run([str(self.binary), "io"], check=True, timeout=5)

    def test_thread_creation_failure_in_both_worker_pools(self):
        for failed_call in [1, 8, 9]:
            subprocess.run([str(self.startup), str(failed_call)], check=True, timeout=5)
