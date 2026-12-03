# OS Challenge Server

A C11 TCP server for the OS challenge. It searches an integer interval for a
value whose SHA-256 digest matches a request, using the course-provided
`lonesha256` implementation.

## Protocol and design

Each TCP connection carries one 49-byte request and receives one 8-byte
response before the connection is closed.

| Request bytes | Field |
| --- | --- |
| 0–31 | SHA-256 digest |
| 32–39 | Start, unsigned 64-bit big-endian |
| 40–47 | End, unsigned 64-bit big-endian |
| 48 | Priority, 1–16 (16 is highest) |

The search interval is `[start, end)`. Candidates are hashed as unsigned
64-bit little-endian values. The response is the matching value encoded as an
unsigned 64-bit big-endian integer. The implementation returns zero if no
match is found; zero can also be a valid matching value.

The server listens on all IPv4 interfaces. The current implementation uses:

- 64 I/O threads to accept connections and read requests.
- One compute worker per online CPU.
- A queue with 16 priority levels.
- Chunks of 50,000 candidates so scheduling can be reconsidered during long searches.
- Aging of one effective priority level per 200 ms since a job was first queued.
- A thread-safe cache containing up to 200,000 results found during the current
  server process. Cached answers are checked against the requested interval.
- A five-second deadline for receiving a complete request.

## Build and run

The local build requires a C11 compiler, Make, and POSIX threads. The Python
tests and local smoke-test client require Python 3.

From the repository root:

```sh
make
./server 5003
```

The Makefile builds `./server` with `-O2` by default. The server requires
exactly one argument: a port number between 1 and 65535. Stop it with Ctrl+C.

In another terminal, send a local smoke-test request:

```sh
sh run-client.sh 5003
```

This searches `[1, 2)` for the digest of `1` and expects the answer `1`.
This script is a small Python client; the official course client is supplied
separately in
[os-challenge-common](https://github.com/dtu-ese/os-challenge-common).

For CLion or another CMake workflow:

```sh
cmake -S . -B cmake-build-release -DCMAKE_BUILD_TYPE=Release
cmake --build cmake-build-release
./cmake-build-release/server 5003
```

In CLion, select the `server` target and set its program arguments to `5003`.

## Course VMs

Set the path to the course files in each terminal:

```sh
export OS_CHALLENGE_COMMON="/path/to/os-challenge-common"
```

The course Vagrant VMs named `server` and `client` must already be running.
The helper selects the `arm64` or `x86_64` Vagrant directory based on the
host architecture. If the variable is omitted, the parent directory of this
repository is used as the course directory.

Start the server in one terminal:

```sh
sh run-vm.sh server
```

The helper transfers the current project files to a temporary directory in
the server VM, builds them there, and starts the server on port 5003.

Run one of the course client configurations in another terminal:

```sh
sh run-vm.sh client
sh run-vm.sh client-milestone
sh run-vm.sh client-final
```

Each command runs the corresponding course script in the client VM.

## Tests

Run the unit and integration suite from the repository root:

```sh
make
python3 -m unittest discover -s tests -v
```

The tests cover protocol sizes and byte order, interval boundaries, hashing,
cache behavior, priority scheduling, startup failures, fragmented requests,
concurrent clients, and repeated connections. Some checks use a stream adapter
to exercise the C workers without opening TCP listening ports. TCP checks may
be skipped if the environment forbids socket binding; inspect the test output.

For the supplied cache test, start a fresh server in one terminal, then run:

```sh
python3 tests/manual/test_cache.py 5003
```

For the full audit, including optimization and sanitizer builds and official
client configurations:

```sh
python3 tests/run_audit.py --common "/path/to/os-challenge-common"
```

The audit writes logs and a `summary.json` under `tests/artifacts/`. Add
`--skip-long` to omit the full milestone and final runs. Use `--no-tcp`
when TCP is unavailable; that mode does not verify TCP or the official client.
Sanitizer support depends on the compiler and operating system.

Record the commit, architecture, environment, commands, and actual results
for each verification run. ARM64 and Linux x86-64 results must be identified
separately, and a cloud test machine must not be described as the course VM.

## Repository layout

| Path | Purpose |
| --- | --- |
| `src/main.c` | Validates the port and starts the server |
| `src/server.c`, `src/server.h` | TCP handling, workers, queue, scheduling, and responses |
| `src/solver.c`, `src/solver.h` | Searches candidate intervals |
| `src/Hash.c`, `src/Hash.h`, `src/lonesha256.h` | SHA-256 wrapper and supplied implementation |
| `src/Cache.c`, `src/Cache.h` | Thread-safe result cache |
| `src/messages.h` | Active protocol constants and endian helpers |
| `provided/` | Original course headers |
| `tests/` | Python tests, C checks, stream support, and audit runner |
| `tests/manual/` | Supplied cache test and its stream runner |
| `tests/artifacts/` | Generated logs and summaries; ignored by Git |
| `Makefile`, `CMakeLists.txt` | Make and CMake builds |
| `run-client.sh`, `run-vm.sh` | Local smoke test and course-VM helpers |
| `.gitlab-ci.yml` | GitLab CI configuration |

## Branches and submission

- `main`: default branch containing the selected server implementation.
- `Fred`: development history for the queue and worker implementation.
- `seb-kode`: earlier request handling and solver development.

The final submission refers to an exact commit, so later changes to a branch
do not change the submitted version. Use `git rev-parse HEAD` to identify a
checkout's commit.

The course's `submission.py final` generates a file named
`<group-name>-final.csv` with one line containing `group-name,commit-hash`
and no header. Submit this CSV on DTU Learn and the report as a separate PDF.
Ensure the registered repository URL points to this repository and that the
instructors can read it. The report must identify each experiment's lead
implementer and student number; experiment source and configurations must
also be retained in the repository.
