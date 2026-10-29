"""Unit tests for reverse hashing and the provided SHA-256 wrapper."""

import ctypes
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
U64_MAX = (1 << 64) - 1


class SolverTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tempdir = tempfile.TemporaryDirectory(prefix="os-challenge-tests-")
        library = Path(cls.tempdir.name) / ("libsolver.dylib" if sys.platform == "darwin" else "libsolver.so")
        shared_flag = "-dynamiclib" if sys.platform == "darwin" else "-shared"
        subprocess.run(
            [
                "cc",
                "-std=c11",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                "-fPIC",
                shared_flag,
                "-Isrc",
                "src/Hash.c",
                "src/solver.c",
                "-o",
                str(library),
            ],
            cwd=ROOT,
            check=True,
        )

        cls.lib = ctypes.CDLL(str(library))
        cls.solver_find = cls.lib.solver_find
        cls.solver_find.argtypes = [
            ctypes.POINTER(ctypes.c_uint8),
            ctypes.c_uint64,
            ctypes.c_uint64,
            ctypes.POINTER(ctypes.c_uint64),
        ]
        cls.solver_find.restype = ctypes.c_int
        cls.addClassCleanup(cls.tempdir.cleanup)

    def digest_for(self, number):
        # Independent reference: the assignment specifies 8 little-endian
        # input bytes, while packet integers themselves are network-order.
        return hashlib.sha256(number.to_bytes(8, "little")).digest()

    def solve(self, digest, start, end, initial=0xA5A5A5A5A5A5A5A5):
        digest_array = (ctypes.c_uint8 * 32).from_buffer_copy(digest)
        answer = ctypes.c_uint64(initial)
        found = self.solver_find(digest_array, start, end, ctypes.byref(answer))
        return found, answer.value

    def test_little_endian_sha256_and_inclusive_start(self):
        found, answer = self.solve(self.digest_for(1), 1, 2)
        self.assertEqual((found, answer), (1, 1))

    def test_zero_is_a_valid_answer(self):
        found, answer = self.solve(self.digest_for(0), 0, 1)
        self.assertEqual((found, answer), (1, 0))

    def test_end_is_exclusive(self):
        sentinel = 0xA5A5A5A5A5A5A5A5
        found, answer = self.solve(self.digest_for(2), 1, 2, sentinel)
        self.assertEqual(found, 0)
        self.assertEqual(answer, sentinel)

    def test_candidate_outside_interval_is_not_returned(self):
        found, _ = self.solve(self.digest_for(100), 101, 102)
        self.assertEqual(found, 0)

    def test_unsigned_values_above_signed_64_bit_range(self):
        value = 0xFEDCBA9876543210
        self.assertLess(value + 1, U64_MAX)
        found, answer = self.solve(self.digest_for(value), value, value + 1)
        self.assertEqual((found, answer), (1, value))

    def test_empty_or_reversed_interval_is_rejected(self):
        digest = self.digest_for(1)
        self.assertEqual(self.solve(digest, 1, 1)[0], 0)
        self.assertEqual(self.solve(digest, 2, 1)[0], 0)

    def test_no_match_does_not_change_output(self):
        sentinel = 123456789
        found, answer = self.solve(bytes(32), 0, 10, sentinel)
        self.assertEqual(found, 0)
        self.assertEqual(answer, sentinel)

    def test_null_arguments_are_rejected(self):
        out = ctypes.c_uint64(99)
        self.assertEqual(self.solver_find(None, 0, 1, ctypes.byref(out)), 0)
        digest = (ctypes.c_uint8 * 32).from_buffer_copy(self.digest_for(0))
        self.assertEqual(self.solver_find(digest, 0, 1, None), 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
