#!/bin/sh
set -eu

port=${1:-5003}

exec python3 - "$port" <<'PY'
import hashlib
import socket
import struct
import sys

port = int(sys.argv[1])
answer = 1
digest = hashlib.sha256(struct.pack("<Q", answer)).digest()
request = digest + struct.pack("!Q", answer) + struct.pack("!Q", answer + 1) + b"\x01"

with socket.create_connection(("127.0.0.1", port), timeout=5) as client:
    client.sendall(request)
    client.shutdown(socket.SHUT_WR)
    response = bytearray()
    while len(response) < 8:
        chunk = client.recv(8 - len(response))
        if not chunk:
            break
        response.extend(chunk)

if len(response) != 8:
    raise SystemExit(f"Serveren returnerede {len(response)} bytes; forventede 8.")

received = struct.unpack("!Q", response)[0]
print(f"Forventet svar: {answer}; serverens svar: {received}")
if received != answer:
    raise SystemExit(1)
PY
