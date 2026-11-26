#!/usr/bin/env python3
"""Reproducible audit. Run from any directory; results go to tests/artifacts.

python3 tests/run_audit.py --no-tcp
python3 tests/run_audit.py --common /path/to/os-challenge-common

The full run includes the official milestone/final configurations (several
minutes). --skip-long keeps the short official seed/repetition/burst matrix.
"""
import argparse
from contextlib import contextmanager
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import socket
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
BASE = ["cc", "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-pthread", "-Isrc"]
MODULES = ["src/Hash.c", "src/Cache.c", "src/solver.c"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--common", type=Path, help="course os-challenge-common directory")
    parser.add_argument("--no-tcp", action="store_true", help="explicitly omit TCP and official-client tests")
    parser.add_argument("--skip-long", action="store_true", help="omit full milestone/final runs")
    args = parser.parse_args()
    folder = ROOT / "tests/artifacts" / datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S.%fZ")
    folder.mkdir(parents=True)
    report = {
        "platform": platform.platform(), "machine": platform.machine(), "cpus": os.cpu_count(),
        "tcp_requested": not args.no_tcp, "long_official_requested": not args.skip_long,
        "source_sha256": {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
                          for p in sorted((ROOT / "src").iterdir()) if p.is_file()},
        "results": [],
    }

    def save():
        (folder / "summary.json").write_text(json.dumps(report, indent=2) + "\n")

    def run(name, command, timeout=120, environment=None):
        print(f"RUN  {name}", flush=True)
        started = time.monotonic()
        path = folder / (name + ".log")
        with path.open("w") as log:
            log.write(shlex.join(map(str, command)) + "\n")
            log.flush()
            try:
                result = subprocess.run(list(map(str, command)), cwd=ROOT, stdout=log,
                                        stderr=subprocess.STDOUT, timeout=timeout, env=environment)
                code = result.returncode
            except subprocess.TimeoutExpired:
                log.write("\nTIMEOUT\n")
                code = 124
        entry = {"name": name, "exit_code": code, "seconds": round(time.monotonic() - started, 3),
                 "log": path.name, "status": "PASS" if code == 0 else "FAIL"}
        report["results"].append(entry)
        save()
        print(f"{entry['status']} {name} ({entry['seconds']} s)", flush=True)
        if code != 0:
            print(path.read_text(errors="replace")[-8000:], flush=True)
            raise RuntimeError(f"{name} failed; see {path}")
        return path, entry

    @contextmanager
    def server(binary):
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        log_path = folder / f"server-{port}.log"
        with log_path.open("w") as log:
            process = subprocess.Popen([str(binary), str(port)], cwd=ROOT, stdout=log, stderr=log)
            try:
                deadline = time.monotonic() + 10
                while True:
                    if process.poll() is not None:
                        raise RuntimeError(f"server exited on startup: {log_path.read_text()}")
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=0.1):
                            break
                    except OSError:
                        if time.monotonic() >= deadline:
                            raise RuntimeError("server did not accept connections within 10 s")
                        time.sleep(0.02)
                # A successful TCP handshake only proves listen() is active;
                # the server may still be creating its IO and compute workers.
                # Exercise one valid empty-range request, then let the worker
                # pool settle before starting large connection bursts.
                time.sleep(1)
                with socket.create_connection(("127.0.0.1", port), timeout=5) as probe:
                    probe.sendall(bytes(49))
                    response = bytearray()
                    while len(response) < 8:
                        chunk = probe.recv(8 - len(response))
                        if not chunk:
                            raise RuntimeError("server closed the readiness request early")
                        response.extend(chunk)
                    if response != bytes(8):
                        raise RuntimeError("server returned an invalid readiness response")
                yield port
            finally:
                if process.poll() is None:
                    process.terminate()
                process.wait(timeout=10)

    try:
        run("make-clean", ["make", "clean"])
        run("make", ["make", "CFLAGS=-std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -pthread"])
        binaries = {}
        for name, flags in {
            "o2": ["-O2"], "o3": ["-O3"],
            "asan-ubsan": ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"],
            "tsan": ["-O1", "-g", "-fsanitize=thread", "-fno-omit-frame-pointer"],
        }.items():
            binary = folder / f"server-{name}"
            run(f"build-server-{name}", BASE + flags + ["src/main.c", "src/server.c"] + MODULES + ["-o", binary])
            binaries[name] = binary
            for target in ["core", "worker"]:
                source = f"tests/{target}_checks.c"
                check = folder / f"{target}-{name}"
                run(f"build-{target}-{name}", BASE + flags + [source] + MODULES + ["-o", check])
                for case in (["cache", "queue", "io"] if target == "core" else [None]):
                    run(f"{target}-{name}" + (f"-{case}" if case else ""),
                        [check] + ([case] if case else []), timeout=60)

        environment = os.environ.copy()
        environment["OS_CHALLENGE_SERVER"] = str(binaries["o2"])
        if args.no_tcp:
            environment["OS_CHALLENGE_SKIP_TCP"] = "1"
        unit_log, _ = run("unittest", [sys.executable, "-m", "unittest", "discover", "-s", "tests", "-v"],
                          timeout=180, environment=environment)
        run("provided-cache-stream", [sys.executable, "tests/manual/run_cache_stream.py"], timeout=180)

        cmake = shutil.which("cmake")
        if cmake is None:
            candidate = Path("/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake")
            if candidate.is_file():
                cmake = str(candidate)
        if cmake:
            run("cmake-configure", [cmake, "-S", ROOT, "-B", folder / "cmake", "-DCMAKE_BUILD_TYPE=Debug", "-DCMAKE_C_FLAGS=-Werror"])
            run("cmake-build", [cmake, "--build", folder / "cmake", "-j", "4"])

        if args.no_tcp:
            report["tcp_status"] = "NOT EXECUTED: --no-tcp; stream tests do not prove TCP/VM reliability"
            print(report["tcp_status"], flush=True)
        else:
            # A skipped test suite is not acceptable evidence for a full audit.
            with socket.socket() as probe:
                probe.bind(("127.0.0.1", 0))
            if "skipped" in unit_log.read_text():
                raise RuntimeError("unittest skipped checks; the TCP audit is incomplete")
            for name in ["o3", "asan-ubsan", "tsan"]:
                environment = os.environ.copy()
                environment["OS_CHALLENGE_SERVER"] = str(binaries[name])
                environment["ASAN_OPTIONS"] = "halt_on_error=1:abort_on_error=1"
                environment["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
                environment["TSAN_OPTIONS"] = "halt_on_error=1"
                for pattern in ["test_server.py", "test_tcp_extended.py"]:
                    run(f"tcp-{name}-{pattern[:-3]}", [sys.executable, "-m", "unittest", "discover", "-s", "tests", "-p", pattern, "-v"],
                        timeout=180, environment=environment)
            with server(binaries["o2"]) as port:
                run("provided-cache-tcp", [sys.executable, "tests/manual/test_cache.py", str(port)], timeout=180)
            report["tcp_status"] = "PASS"

            if args.common is None:
                raise RuntimeError("pass --common /path/to/os-challenge-common to verify the official client")
            common = args.common.expanduser().resolve()
            arch = "arm64" if platform.machine() in ("arm64", "aarch64") else "x86_64"
            system = "macos" if sys.platform == "darwin" else "linux"
            client = common / arch / "bin" / system / "client"
            if not client.is_file():
                raise FileNotFoundError(client)
            # A fresh server per case avoids cache carry-over between benchmarks.
            cases = [("basic", [1234, 20, 1, 10, 0, 100000, 0])]
            for seed, rep, priority in [(1234, 0, 0), (5041, 20, 0.5), (3435245, 100, 1.5)]:
                cases.append((f"burst-{seed}-rep{rep}", [seed, 200, 0, 100000, rep, 0, priority]))
            if not args.skip_long:
                cases.extend([
                    ("milestone", [3435245, 100, 0, 30000000, 20, 600000, 1.5]),
                    ("final", [5041, 500, 0, 30000000, 20, 600000, 1.5]),
                ])
            for name, configuration in cases:
                with server(binaries["o2"]) as port:
                    path, entry = run("official-" + name, [client, "127.0.0.1", port] + configuration, timeout=1800)
                rows = re.findall(r"^\[\s*([01])\s+(\d+)\s+(\d+)\s+(\d+)\]\s+(\d+)", path.read_text(), re.MULTILINE)
                if len(rows) != configuration[1] or any(row[0] != "1" or row[1] != row[2] for row in rows):
                    entry["status"] = "FAIL"
                    raise RuntimeError(f"{name}: missing or incorrect official-client responses")
                entry["requests"] = len(rows)
                entry["reliability_percent"] = 100
                entry["weighted_score_us"] = sum(int(row[3]) * int(row[4]) for row in rows) / len(rows)
                save()
            report["official_client_status"] = "PASS short cases" if args.skip_long else "PASS including full milestone/final"
        report["status"] = "AVAILABLE CHECKS PASS; TCP/official unverified" if args.no_tcp else "PASS"
    except (OSError, subprocess.SubprocessError, RuntimeError) as error:
        report["status"] = "INCOMPLETE OR FAILED"
        report["error"] = str(error)
        print(f"STOP {error}", flush=True)
        save()
        return 1
    save()
    print(f"{report['status']}\nResults: {folder / 'summary.json'}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
