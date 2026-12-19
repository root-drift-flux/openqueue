# openqueue

A bounded single-producer/single-consumer (SPSC) pointer queue written in ISO C11. It stores `void *` values in a fixed power-of-two ring allocated once at creation. Push and pop never block, never allocate, and never take a lock. Atomic acquire/release operations order the producer and consumer.

## Features

- Opaque queue handle and explicit status codes for full, empty, invalid arguments, allocation failure, and capacity overflow
- Power-of-two capacity chosen by rounding the requested size up, with overflow checks
- Non-blocking `oq_try_push` and `oq_try_pop` that leave the queue unchanged on every non-success status
- `NULL` is a valid queued value
- No allocations after `oq_create`
- Monotonic head and tail counters that remain correct across `size_t` wraparound
- C11 `<stdatomic.h>` on GCC and Clang, and an Interlocked-based adapter for MSVC
- Standard C11 with no runtime dependencies. The core library includes no POSIX or Win32 headers.

## Requirements

- A hosted ISO C11 compiler with 8-bit bytes. Compilation stops with `#error` otherwise.
- CMake 3.16 or newer, or GNU Make for the Makefile workflow.
- Thread support is needed only by the stress and benchmark harnesses, which use `platform_thread.c`. The library does not need a threading library.

The library is not internally synchronized. It supports exactly one producer thread and exactly one consumer thread. See [docs/DESIGN.md](docs/DESIGN.md) for the full contract.

## Public API

Header: `openqueue.h`.

```c
struct openqueue;

enum oq_status {
    OQ_OK = 0,
    OQ_EMPTY = 1,
    OQ_FULL = 2,
    OQ_INVALID_ARGUMENT = -1,
    OQ_OUT_OF_MEMORY = -2,
    OQ_CAPACITY_OVERFLOW = -3
};

const char *oq_status_string(enum oq_status status);
enum oq_status oq_create(size_t requested_capacity, struct openqueue **out_queue);
void oq_destroy(struct openqueue *queue);
enum oq_status oq_try_push(struct openqueue *queue, void *item);
enum oq_status oq_try_pop(struct openqueue *queue, void **out_item);
size_t oq_capacity(const struct openqueue *queue);
size_t oq_size(const struct openqueue *queue);
```

- `oq_create` rounds `requested_capacity` up to the next power of two. The requested value must be at least 2.
- `oq_capacity` returns the usable slot count. `oq_size` returns an approximate count that must not be used for synchronization.
- `oq_try_push` returns `OQ_FULL` when no slot is free. `oq_try_pop` returns `OQ_EMPTY` without writing `*out_item` when the queue is empty.
- `oq_destroy(NULL)` and `oq_status_string` are safe at any time. Destroying a queue while a producer or consumer is using it is unsupported.

## Example

[`examples/basic.c`](examples/basic.c) is the same program as the snippet below.

```c
#include <stdio.h>
#include "openqueue.h"

int main(void)
{
    struct openqueue *queue = NULL;
    if (oq_create(3, &queue) != OQ_OK) {
        return 1;
    }

    int first = 1;
    int second = 2;
    if (oq_try_push(queue, &first) != OQ_OK ||
        oq_try_push(queue, &second) != OQ_OK) {
        oq_destroy(queue);
        return 1;
    }

    void *item = NULL;
    while (oq_try_pop(queue, &item) == OQ_OK) {
        printf("%d\n", *(int *)item);
    }

    oq_destroy(queue);
    return 0;
}
```

The example prints `1` and `2`. A capacity of 3 rounds up to 4.

## Build and test

With CMake:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    -DOPENQUEUE_BUILD_TESTS=ON -DOPENQUEUE_BUILD_STRESS=ON \
    -DOPENQUEUE_BUILD_BENCHMARKS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --prefix /path/to/prefix
```

CMake options:

| Option | Default | Purpose |
| --- | --- | --- |
| `OPENQUEUE_BUILD_TESTS` | `ON` when top-level, otherwise `OFF` | Unit tests and CTest entries |
| `OPENQUEUE_BUILD_STRESS` | `OFF` | Threaded stress harness and its CTest entries |
| `OPENQUEUE_BUILD_BENCHMARKS` | `OFF` | Benchmark runner and smoke test |
| `OPENQUEUE_BUILD_FUZZER` | `OFF` | libFuzzer harness (requires Clang) |
| `OPENQUEUE_WARNINGS_AS_ERRORS` | `OFF` | `-Werror` or `/WX` |

With Make:

| Command | Purpose |
| --- | --- |
| `make` | Build `libopenqueue.a` |
| `make test` | Run the unit tests |
| `make stress` | Run the stress harness (`STRESS_ARGS="0x12345678 100000"` sets seed and operations) |
| `make bench` | Run the benchmark (`BENCH_RUNS=10` sets the run count, 1 to 100) |
| `make fuzz` | Build the libFuzzer harness with ASan and UBSan and run it for `FUZZ_TIME` seconds |
| `make memcheck` | Run the unit tests under Valgrind memcheck |
| `make helgrind` | Run the stress harness under Helgrind (best-effort, see [docs/TESTING.md](docs/TESTING.md)) |
| `make tsan` | Build and run the stress harness with ThreadSanitizer (`TSAN_CC` defaults to `gcc`) |
| `make sanitize` | Run the unit and stress tests with ASan and UBSan |
| `make werror` | Build and test with warnings as errors |
| `make format-check` / `make format` | Check or apply `clang-format` |
| `make tidy` | Run `clang-tidy` |
| `make clean` | Remove generated binaries, fuzz corpus copies, and fuzzer artifacts |

## CI

`.github/workflows/ci.yml` runs these jobs on every push and pull request:

- `build-and-test`: Ubuntu GCC, Ubuntu Clang, `macos-15-intel` Clang, and Windows MSVC, Release, with tests, stress, benchmarks, and warnings as errors
- `sanitizers`: Ubuntu Clang with ASan and UBSan
- `thread-sanitizer`: Ubuntu Clang with ThreadSanitizer, running the unit and stress tests. ASan is not combined with it.
- `coverage`: Ubuntu GCC with `--coverage`, exact `.gcno` count checks, and uploaded `.gcov` reports
- `quality`: `make format-check`, `make tidy`, and `make werror`
- `fuzzing`: a 5-second libFuzzer run over the committed corpus
- `package-consumer`: installs the package and builds and runs the C and C++ consumers
- `linux-32-bit`: `-m32` build and tests on Ubuntu

## Documentation

- [docs/DESIGN.md](docs/DESIGN.md): representation, invariants, memory ordering, wraparound reasoning, tradeoffs, and non-goals
- [docs/TESTING.md](docs/TESTING.md): test layers, commands, tool results, and known limitations
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md): methodology, environment, and measured throughput

## Limitations

- Exactly one producer thread and one consumer thread. There is no MPMC, blocking, or waiting API.
- The queue stores pointers only. The caller owns the pointed-to objects.
- Capacity is fixed at creation and cannot be resized.
- Windows (MSVC), macOS (Clang), 32-bit Linux, and the Clang ThreadSanitizer job are verified by CI, not on the development machine. Local verification covers GCC and Clang on Linux.

## Needs improvement

- The benchmark uses `timespec_get(TIME_UTC)` (wall clock) rather than a monotonic clock; an NTP step can skew a sample, though the median reduces this.
- Join failure and Windows close failure paths in the test-only thread adapter cannot be forced by tests; the Windows path is compiled and run only by CI.

## License

This project is released into the public domain under the Unlicense. See [LICENSE](LICENSE).
