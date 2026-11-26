"""Real server workers with socketpair transport; no TCP port is opened."""
import atexit
import ctypes
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
_library = None


def start_adapter():
    global _library
    if _library is not None:
        return _library
    temporary = tempfile.TemporaryDirectory(prefix="os-challenge-stream-")
    atexit.register(temporary.cleanup)
    path = Path(temporary.name) / ("workers.dylib" if sys.platform == "darwin" else "workers.so")
    subprocess.run([
        "cc", "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
        "-O2", "-pthread", "-fPIC", "-dynamiclib" if sys.platform == "darwin" else "-shared",
        "-Isrc", "tests/stream_adapter.c", "src/Hash.c", "src/Cache.c",
        "src/solver.c", "-o", str(path),
    ], cwd=ROOT, check=True)
    library = ctypes.CDLL(str(path))
    library.adapter_start.argtypes = [ctypes.c_uint]
    library.adapter_start.restype = ctypes.c_int
    library.adapter_submit.argtypes = [ctypes.c_int]
    library.adapter_submit.restype = ctypes.c_int
    if library.adapter_start(min(os.cpu_count() or 1, 8)) != 0:
        raise RuntimeError("could not start stream adapter")
    _library = library
    return library


def create_connection(address=None, timeout=10, **kwargs):
    del address, kwargs
    library = start_adapter()
    server, client = socket.socketpair()
    fd = os.dup(server.fileno())
    server.close()
    if library.adapter_submit(fd) != 0:
        os.close(fd)
        client.close()
        raise RuntimeError("could not submit connected stream")
    client.settimeout(timeout)
    return client
