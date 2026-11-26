"""Repeat the stream/cache edge cases against the real TCP executable."""
import socket
import test_server
import test_stream


class ExtendedTCPTests(test_stream.StreamWorkerTests):
    @classmethod
    def setUpClass(cls):
        test_server.ServerTests.setUpClass.__func__(cls)

    @classmethod
    def stop_server(cls):
        test_server.ServerTests.stop_server.__func__(cls)

    def connect(self):
        return socket.create_connection(self.address, timeout=10)
