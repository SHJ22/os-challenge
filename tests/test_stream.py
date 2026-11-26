"""Protocol/cache/concurrency coverage through the actual C worker functions.

TCP integration remains a separate test class in test_server.py.
"""
import concurrent.futures
import os
from pathlib import Path
import random
import socket
import struct
import time
import unittest

from stream_support import create_connection, start_adapter
from test_server import make_request, receive_exact


class StreamWorkerTests(unittest.TestCase):
    connect = staticmethod(create_connection)

    @classmethod
    def setUpClass(cls):
        start_adapter()

    def ask(self, answer, start=None, end=None, priority=1, fragmented=False):
        with self.connect() as client:
            payload = make_request(answer, priority=priority, start=start, end=end)
            if fragmented:
                for position in range(0, len(payload), 3):
                    client.sendall(payload[position:position + 3])
                    time.sleep(0.001)
            else:
                client.sendall(payload)
            response = receive_exact(client, 8)
            self.assertEqual(len(response), 8)
            self.assertEqual(client.recv(1), b"")
            return struct.unpack("!Q", response)[0]

    def test_zero_and_unsigned_boundary_values(self):
        for value in [0, 1, 255, 256, (1 << 32), (1 << 63), (1 << 64) - 2]:
            with self.subTest(value=value):
                self.assertEqual(self.ask(value), value)

    def test_random_hashes_byte_order_and_every_priority(self):
        random_source = random.Random(2159)
        for i in range(128):
            value = random_source.randrange(1, (1 << 64) - 100)
            self.assertEqual(self.ask(value, value - 7, value + 3, 1 + i % 16), value)

    def test_cached_answers_respect_all_interval_boundaries(self):
        self.assertEqual(self.ask(500, 0, 1000), 500)
        for low, high in [(600, 1000), (0, 400), (0, 500), (500, 500), (700, 500)]:
            with self.subTest(start=low, end=high):
                self.assertEqual(self.ask(500, low, high), 0)
        self.assertEqual(self.ask(500, 500, 501), 500)

    def test_unsuccessful_search_does_not_poison_cache(self):
        self.assertEqual(self.ask(98765, 0, 20), 0)
        self.assertEqual(self.ask(98765, 98765, 98766), 98765)
        self.assertEqual(self.ask(98765, 0, 20), 0)

    def test_fragmented_packet(self):
        self.assertEqual(self.ask(43210, fragmented=True), 43210)

    def test_half_closed_client_can_still_receive_answer(self):
        with self.connect() as client:
            client.sendall(make_request(742))
            client.shutdown(socket.SHUT_WR)
            self.assertEqual(receive_exact(client, 8), struct.pack("!Q", 742))
            self.assertEqual(client.recv(1), b"")

    def test_chunk_boundary_near_uint64_max_does_not_overflow(self):
        maximum = (1 << 64) - 1
        self.assertEqual(self.ask(maximum - 1, maximum - 50010, maximum), maximum - 1)

    def test_256_distinct_requests_from_32_concurrent_clients(self):
        values = [123456700 + i for i in range(256)]
        with concurrent.futures.ThreadPoolExecutor(max_workers=32) as pool:
            actual = list(pool.map(lambda n: self.ask(n, n - 50, n + 1, 1 + n % 16), values))
        self.assertEqual(actual, values)

    def test_12_identical_requests_all_complete(self):
        with concurrent.futures.ThreadPoolExecutor(max_workers=12) as pool:
            futures = [pool.submit(self.ask, 170000, 0, 200000, 1 + i) for i in range(12)]
            actual = [future.result(timeout=20) for future in futures]
        self.assertEqual(actual, [170000] * 12)

    def test_incomplete_packets_release_all_readers(self):
        clients = [self.connect() for _ in range(8)]
        try:
            for client in clients:
                client.sendall(b"partial")
            before = time.monotonic()
            self.assertEqual(self.ask(7654321), 7654321)
            self.assertLess(time.monotonic() - before, 8)
        finally:
            for client in clients:
                client.close()

    def test_disconnected_clients_do_not_stop_workers(self):
        for _ in range(40):
            with self.connect() as client:
                client.sendall(b"incomplete")
        for i in range(40):
            with self.connect() as client:
                client.sendall(make_request(50000 + i))
        self.assertEqual(self.ask(888888), 888888)

    def test_2000_repeated_connections(self):
        descriptors = Path("/proc/self/fd") if Path("/proc/self/fd").exists() else Path("/dev/fd")
        before = len(os.listdir(descriptors))
        for i in range(2000):
            value = 6000000 + i % 100
            self.assertEqual(self.ask(value), value)
        self.assertLessEqual(len(os.listdir(descriptors)), before + 2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
