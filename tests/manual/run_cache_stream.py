"""Run the supplied test unchanged, substituting socketpair for TCP transport.

This validates the workers/cache and timings locally, not the real TCP endpoint.
"""
from pathlib import Path
import runpy
import socket
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests"))
from stream_support import create_connection, start_adapter

start_adapter()
socket.create_connection = create_connection
sys.argv = [str(Path(__file__).with_name("test_cache.py")), "1"]
print("TRANSPORT: socketpair adapter; actual C IO/compute workers; no TCP bind/listen test", flush=True)
runpy.run_path(sys.argv[0], run_name="__main__")
