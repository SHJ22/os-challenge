"""Tests for the packet layout and server command-line contract."""

from pathlib import Path
import os
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class PacketContractTests(unittest.TestCase):
    def test_packet_sizes_and_offsets_match_the_assignment(self):
        source = r'''
#include "messages.h"

_Static_assert(SHA256_DIGEST_LENGTH == 32, "SHA-256 digest must be 32 bytes");
_Static_assert(PACKET_REQUEST_SIZE == 49, "request packet must be 49 bytes");
_Static_assert(PACKET_REQUEST_HASH_OFFSET == 0, "hash must be the first field");
_Static_assert(PACKET_REQUEST_START_OFFSET == 32, "start must follow the hash");
_Static_assert(PACKET_REQUEST_END_OFFSET == 40, "end must follow start");
_Static_assert(PACKET_REQUEST_PRIO_OFFSET == 48, "priority must be byte 48");
_Static_assert(PACKET_RESPONSE_SIZE == 8, "response packet must be 8 bytes");
_Static_assert(PACKET_RESPONSE_ANSWER_OFFSET == 0, "answer must be the first field");

int main(void) { return 0; }
'''
        with tempfile.TemporaryDirectory(prefix="os-challenge-contract-") as tempdir:
            c_file = Path(tempdir) / "packet_contract.c"
            binary = Path(tempdir) / "packet_contract"
            c_file.write_text(source)
            subprocess.run(
                [
                    "cc",
                    "-std=c11",
                    "-Wall",
                    "-Wextra",
                    "-Wpedantic",
                    "-Werror",
                    "-Isrc",
                    str(c_file),
                    "-o",
                    str(binary),
                ],
                cwd=ROOT,
                check=True,
            )
            subprocess.run([str(binary)], check=True)


class CommandLineTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        binary = os.environ.get("OS_CHALLENGE_SERVER")
        if binary is None:
            subprocess.run(["make", "server"], cwd=ROOT, check=True)
        cls.server = Path(binary).resolve() if binary else ROOT / "server"

    def test_server_requires_exactly_one_argument(self):
        for arguments in ([], ["5003", "extra"]):
            with self.subTest(arguments=arguments):
                result = subprocess.run(
                    [str(self.server), *arguments],
                    text=True,
                    capture_output=True,
                    timeout=3,
                )
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("usage:", result.stderr)

    def test_invalid_ports_are_rejected_before_startup(self):
        for port in ("", "abc", "0", "-1", "65536", "5003x", "999999999999999999999999"):
            with self.subTest(port=port):
                result = subprocess.run(
                    [str(self.server), port],
                    text=True,
                    capture_output=True,
                    timeout=3,
                )
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("invalid port:", result.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
