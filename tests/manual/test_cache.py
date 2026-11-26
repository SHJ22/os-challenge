#!/usr/bin/env python3
"""Cache tests. Usage: test_cache.py PORT   (run against a fresh server)"""
import socket, struct, hashlib, sys, threading, time
port = int(sys.argv[1])
def ask(secret, s, e, p=1):
    h = hashlib.sha256(struct.pack('<Q', secret)).digest()
    t = time.time(); c = socket.create_connection(('127.0.0.1', port), timeout=300)
    c.sendall(h + struct.pack('>QQ', s, e) + bytes([p])); r = b''
    while len(r) < 8: r += c.recv(8 - len(r))
    return struct.unpack('>Q', r)[0], (time.time() - t) * 1000
res = []
def check(name, ok, extra=""): print(("PASS  " if ok else "FAIL  ") + name + extra); res.append(ok)

a, l1 = ask(2_000_000, 0, 3_000_000); b, l2 = ask(2_000_000, 0, 3_000_000)
check("repeat request is correct both times", a == 2_000_000 and b == 2_000_000)
check("repeat is much faster than first", l2 < l1 / 5 and l2 < 50, "  (first %.0f ms, repeat %.1f ms)" % (l1, l2))

ask(500, 0, 1000)                                  # caches the answer 500
check("cached answer below the new range -> 0 (not wrongly reused)", ask(500, 600, 1000)[0] == 0)
check("cached answer above the new range -> 0 (not wrongly reused)", ask(500, 0, 400)[0] == 0)
check("cached answer at range start still found", ask(500, 500, 501)[0] == 500)
check("cached answer at exclusive end not reused", ask(500, 0, 500)[0] == 0)

out = []
ths = [threading.Thread(target=lambda: out.append(ask(2_700_000, 0, 3_000_000, 1 + len(out) % 16))) for _ in range(12)]
t0 = time.time(); [t.start() for t in ths]; [t.join() for t in ths]; wall = time.time() - t0
check("12 simultaneous identical hard requests all correct", all(o[0] == 2_700_000 for o in out), "  (wall %.0f ms)" % (wall * 1000))

ok = True
for i in range(200):
    secret = 10_000 + i * 31
    if ask(secret, 0, 80_000)[0] != secret: ok = False
    if ask(secret, 0, 80_000)[0] != secret: ok = False
check("200 distinct hashes, each asked twice, all correct", ok)
print("%d/%d checks passed" % (sum(res), len(res))); sys.exit(0 if all(res) else 1)
