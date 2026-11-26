"""Integration tests for the OS challenge's TCP protocol."""

import concurrent.futures
import hashlib
import os
from pathlib import Path
import socket
import struct
import subprocess
import time
import unittest


ROOT = Path(__file__).resolve().parents[1]
HOST = "127.0.0.1"


def make_request(answer, priority=1, start=None, end=None):
    if start is None:
        start = answer
    if end is None:
        end = answer + 1
    digest = hashlib.sha256(struct.pack("<Q", answer)).digest()
    request = (
        digest
        + struct.pack("!Q", start)
        + struct.pack("!Q", end)
        + bytes([priority])
    )
    if len(request) != 49:
        raise AssertionError(f"request has {len(request)} bytes instead of 49")
    return request


def receive_exact(sock, length):
    received = bytearray()
    while len(received) < length:
        chunk = sock.recv(length - len(received))
        if not chunk:
            break
        received.extend(chunk)
    return bytes(received)


def exchange(address, answer, priority=1, fragmented=False, start=None, end=None):
    with socket.create_connection(address, timeout=5) as client:
        client.settimeout(5)
        payload = make_request(answer, priority, start, end)
        if fragmented:
            for byte in payload:
                client.sendall(bytes([byte]))
        else:
            client.sendall(payload)

        # A conforming server processes the complete 49-byte packet without
        # waiting for the client to close its sending side.
        response = receive_exact(client, 8)
        if len(response) != 8:
            raise AssertionError(f"expected an 8-byte response, got {len(response)}")
        if client.recv(1) != b"":
            raise AssertionError("server did not close the connection after its response")
        return struct.unpack("!Q", response)[0]


class ServerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if os.environ.get("OS_CHALLENGE_SKIP_TCP") == "1":
            raise unittest.SkipTest("TCP tests explicitly disabled; stream coverage is separate")
        binary = os.environ.get("OS_CHALLENGE_SERVER")
        if binary is None:
            subprocess.run(["make", "server"], cwd=ROOT, check=True)
        binary = Path(binary).resolve() if binary else ROOT / "server"

        # TCP bind is disabled in some managed test sandboxes. Mark only the
        # black-box tests skipped there; the solver and CLI tests still run.
        probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            probe.bind((HOST, 0))
            port = probe.getsockname()[1]
        except OSError as exc:
            probe.close()
            raise unittest.SkipTest(f"TCP sockets unavailable in this environment: {exc}")
        probe.close()

        cls.address = (HOST, port)
        cls.server = subprocess.Popen(
            [str(binary), str(port)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            start_new_session=True,
        )
        cls.addClassCleanup(cls.stop_server)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            if cls.server.poll() is not None:
                _, stderr = cls.server.communicate(timeout=5)
                message = stderr.decode(errors="replace")
                if "Operation not permitted" in message:
                    raise unittest.SkipTest(f"TCP bind blocked by the sandbox: {message.strip()}")
                raise RuntimeError(f"server exited before startup: {message}")
            try:
                with socket.create_connection(cls.address, timeout=0.1):
                    return
            except OSError:
                time.sleep(0.01)
        raise RuntimeError("server did not accept TCP connections within 5 seconds")

    @classmethod
    def stop_server(cls):
        if cls.server.poll() is None:
            cls.server.terminate()
        _, stderr = cls.server.communicate(timeout=5)
        for marker in [b"ERROR: AddressSanitizer", b"WARNING: ThreadSanitizer", b"runtime error:"]:
            if marker in stderr:
                raise AssertionError(stderr.decode(errors="replace"))

    def test_known_hash_and_network_byte_order(self):
        self.assertEqual(exchange(self.address, 1), 1)

    def test_fragmented_request_is_read_in_full(self):
        self.assertEqual(exchange(self.address, 42, priority=7, fragmented=True), 42)

    def test_large_unsigned_fields_and_priority_endpoints(self):
        answer = 0xFEDCBA9876543210
        self.assertEqual(exchange(self.address, answer, priority=16), answer)
        self.assertEqual(exchange(self.address, answer, priority=1), answer)

    def test_search_uses_half_open_interval(self):
        answer = 42
        self.assertEqual(
            exchange(self.address, answer, start=40, end=43), answer
        )

    def test_concurrent_requests(self):
        answers = [11, 22, 33, 44, 55, 66, 77, 88]
        with concurrent.futures.ThreadPoolExecutor(max_workers=len(answers)) as pool:
            actual = list(pool.map(lambda n: exchange(self.address, n), answers))
        self.assertEqual(actual, answers)

    def test_abrupt_disconnect_does_not_stop_server(self):
        with socket.create_connection(self.address, timeout=5) as client:
            client.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            client.sendall(b"partial request")
        self.assertEqual(exchange(self.address, 9), 9)
        self.assertIsNone(self.server.poll())

    def test_repeated_connections(self):
        for answer in range(100, 150):
            self.assertEqual(exchange(self.address, answer), answer)
        self.assertIsNone(self.server.poll())


if __name__ == "__main__":
    unittest.main(verbosity=2)
