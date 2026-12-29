# Testing

The test suite has deterministic unit tests, a seeded reference-model test, a threaded stress harness, a libFuzzer harness with a committed seed corpus, a benchmark smoke test, sanitizer and Valgrind runs, coverage collection, package-consumer builds, and formatting and static-analysis checks.

## Test layers

### Unit tests (`tests/test_openqueue.c`)

The unit test includes `openqueue_internal.h`, is built with `NDEBUG` undefined, and checks results with `assert`. It covers:

- Status strings, including an out-of-range status value
- Invalid `oq_create` arguments: `NULL` output pointer and requested capacity below 2
- Capacity rounding for 2, 3, 4, 5, 7, 8, 63, 64, 65, 127, 128, 129, 1024, and 1025
- Overflow for `SIZE_MAX`, `SIZE_MAX / 2 + 2`, and `SIZE_MAX / 4`
- Allocation-failure cleanup: every failure point in `oq_create` is injected and the output pointer is checked
- `NULL` arguments for every public function
- FIFO order, `NULL` as a queued value, and full and empty statuses that leave the output pointer unchanged
- Ring wraparound for capacities 2, 4, and 64 over many rounds
- Counter wraparound: a test-only hook sets the counters to chosen values, and the wrap test sets both to `SIZE_MAX - k`, with `k` set to 0, 1, capacity / 2, and capacity - 1. For capacities 2, 4, and 64, three fill and drain rounds check FIFO order, `OQ_FULL`, `OQ_EMPTY`, and `oq_size` at each step across the wrap. The hook is compiled only with `OPENQUEUE_TESTING`, so it is absent from the library.
- Fail-closed push: the hook sets head ahead of tail by more than capacity, an inconsistent state, and `oq_try_push` must return `OQ_FULL` while `oq_size` stays clamped.
- Popped slots are cleared: the test-only slot hook checks that a slot starts NULL, holds the pushed item, and is NULL again after pop.
- Destroy leaves caller-owned items alone. The check reads each item after `oq_destroy` and then frees it itself, so a queue that freed an item is reported as a use-after-free or double free only under AddressSanitizer or Valgrind, not by a plain build.
- `oq_size` after each operation in a single-threaded sequence
- A seeded reference-model test with a 64-slot model and 20,000 steps per seed, run for four seeds, each from counter value 0 and from `SIZE_MAX - 7`

Run with `make test` or `ctest -R openqueue_unit`. Running `./test_openqueue` directly takes no arguments.

### Stress harness (`tests/stress_openqueue.c`)

One producer thread and one consumer thread run for each capacity in 2, 4, 64, and 1024. Each capacity runs two phases:

- Pointer phase: the producer pushes `operations` distinct addresses. The consumer checks each popped pointer against the expected address in FIFO order and checks that the queue is empty at the end.
- NULL pattern phase: `operations / 4 + 1` items, where every third item is `NULL`.

Both threads yield at pseudo-random points, and a thread that keeps failing to push or pop yields after 64 failed attempts. This exercises the full and empty transitions and avoids busy-spinning.

Usage:

```sh
./stress_openqueue                       # seed 0x9e3779b9, 1000000 operations
./stress_openqueue 0x6d2b79f5 100000     # seed and operation count
```

Seeds are nonzero 32-bit values accepted by `strtoull` with base 0. Operation counts must be nonzero. A failure prints the seed, operation count, capacity, and phase, then exits with status 1, so the same command line reproduces it. Use `make stress STRESS_ARGS="0x12345678 100000"` to pass arguments through Make.

CTest runs two entries, `openqueue_stress` (seed `0x9e3779b9`) and `openqueue_stress_alt_seed` (seed `0x6d2b79f5`), each with 100,000 operations. Both have a 120-second timeout, so a deadlock fails the test.

### Benchmark smoke test (`openqueue_bench_smoke`)

Runs `openqueue_bench 1`. It also checks that each benchmark transfers its items in order. See [BENCHMARKS.md](BENCHMARKS.md).

### Fuzzing (`fuzz/fuzz_openqueue.c`)

The libFuzzer target runs single-threaded. It reads a byte stream as follows:

- Byte 0 selects a requested capacity from `{2, 3, 4, 5, 7, 8, 63, 64, 65, 127, 128}` by modulo 11.
- Each later operation reads one byte, modulo 8, to select an operation:
  - 0 to 3: push. The operation reads one more byte to select one of 256 static pointers. Operation 3 with an odd selector pushes `NULL`.
  - 4 and 5: pop
  - 6: check `oq_capacity`, `oq_size`, and `oq_try_pop(queue, NULL)`
  - 7: `oq_create(SIZE_MAX)` must return `OQ_CAPACITY_OVERFLOW`
- The harness stops after 2048 operations or at the end of the input.

After each operation it checks the status, `oq_size`, and the FIFO order against a reference model. Full and empty statuses are checked against the model's count. At the end it drains the queue and checks that every pointer comes out in order.

Concurrency is not fuzzed. Non-deterministic fuzzing cannot establish concurrent correctness, so that is covered by the stress harness and ThreadSanitizer.

The committed corpus in `fuzz/corpus/` has seven files:

| File | Contents |
| --- | --- |
| `basic` | Capacity 4 with mixed pushes, pops, and a check |
| `empty_full` | Capacity 2, fills to `OQ_FULL`, then drains to `OQ_EMPTY` |
| `null_values` | Capacity 8 with `NULL` items among the pushes |
| `capacity_63` | Requested 63, which rounds to capacity 64 |
| `capacity_65` | Requested 65, which rounds to capacity 128 |
| `overflow_invalid` | `oq_create(SIZE_MAX)` overflow case and a `NULL` out-pointer pop |
| `wrap_roundtrips` | Capacity 2 with 40 push and pop round trips that wrap the ring |

`make fuzz` copies the corpus to `.fuzz-corpus`, so the committed files are never modified. Crash artifacts are written into that copy.

```sh
make fuzz FUZZ_TIME=10
```

The fuzz target needs Clang and is built with `-fsanitize=fuzzer,address,undefined`.

### Sanitizers, memcheck, and race detectors

- `make sanitize` rebuilds the unit and stress tests with ASan and UBSan.
- `make memcheck` runs the unit test under Valgrind memcheck with leak checking.
- `make tsan` builds the stress harness with `-fsanitize=thread` and runs it with 100,000 operations. `TSAN_CC` selects the compiler and defaults to `gcc`. CI uses Ubuntu Clang.
- `make helgrind` runs the stress harness under Helgrind. See the limitations below.

## Results recorded on this machine

Environment: Intel Core Ultra 7 256V, Linux 6.18.48-gentoo-llvm (musl), GCC 15.3.0 (Gentoo Hardened 15.3.0 p8), Clang 22.1.8, CMake 4.3.4, Valgrind 3.27.1, clang-format and clang-tidy 22.1.8. Recorded 2026-12-28.

| Command | Result |
| --- | --- |
| `make test` | Passes |
| `make werror` | Passes (GCC, `-Werror`) |
| `make sanitize` | Passes with ASan and UBSan, no runtime error reports |
| `make memcheck` | 0 errors, all heap blocks freed |
| `make stress` | Passes with seed `0x9e3779b9` and 1,000,000 operations |
| `make tsan` (GCC) | Passes with 100,000 operations |
| `make fuzz FUZZ_TIME=10` | Clang ASan and UBSan, short smoke run, no failures |
| `make format-check` | Passes |
| `make tidy` | Passes |
| CMake GCC Release, tests, stress, benchmarks, warnings as errors | All 4 CTest entries pass |
| CMake Clang Release, same options, plus fuzzer target | All 4 CTest entries pass |
| CMake install and C11/C++11 consumers | Both consumers build and run |
| Coverage (GCC `--coverage -O0`, stress enabled) | Internal test copy of `openqueue.c`: 99.09% lines, 100% branches. Library copy: 66.29% lines, 82.93% branches. The library gaps are allocation-failure and overflow branches that the public-path stress workload does not reach. |

## Tool limitations

These results are observed output, not passing checks.

**Helgrind** does not pass. Running `valgrind --tool=helgrind ./stress_openqueue 0x9e3779b9 20000` reported `ERROR SUMMARY: 284514 errors from 26 contexts`. The reports are in musl's `pthread_exit` and in libc's BSS section, and on the atomic loads and stores in `openqueue_atomic.h`. Helgrind does not model C11 acquire and release ordering, so it flags accesses that the implementation synchronizes correctly. The Makefile target runs without `--error-exitcode`, and its exit status is not used as a signal.

**DRD** does not pass. Running `valgrind --tool=drd ./stress_openqueue 0x9e3779b9 20000` reported `ERROR SUMMARY: 9958062 errors from 42 contexts` in one run. Counts changed between runs; an earlier run reported 5260744 errors from 37 contexts. The conflicts are reported on the atomic accessors and on the queue's `head` and `tail` loads and stores. DRD also does not model C11 atomics. DRD is not part of the Makefile or CI.

**ThreadSanitizer with Clang** does not run locally. On this machine, Clang's TSan runtime exits with status 139 on an empty `main()`, before any openqueue code runs. The `tsan` target therefore defaults to GCC, which runs the stress harness cleanly. The CI `thread-sanitizer` job uses Ubuntu Clang on glibc. It is verified by CI, not on the development machine.

**32-bit Linux** is not verified locally. This machine has no 32-bit sysroot, so `gcc -m32` takes `SIZE_MAX` from the 64-bit headers while `size_t` is 32-bit. Compiling with `-Werror` under that setup reports type-limit and format errors that come from the mismatched headers, not from the queue. The `linux-32-bit` CI job uses `gcc-multilib` and is the verification for this target.

**MSVC and macOS** are not verified locally. The MSVC atomics adapter is compiled only on Windows CI.

## CI jobs

The workflow in `.github/workflows/ci.yml` runs:

- `build-and-test`: Ubuntu GCC, Ubuntu Clang, `macos-15-intel` Clang, and Windows MSVC. Release, tests, stress, benchmarks, and warnings as errors. CTest runs unit, stress, and benchmark smoke entries.
- `sanitizers`: Ubuntu Clang, ASan and UBSan, tests and stress.
- `thread-sanitizer`: Ubuntu Clang, TSan, `ctest -R "openqueue_(unit|stress)"`. This job never includes ASan.
- `coverage`: Ubuntu GCC, `--coverage -O0`, stress enabled, exact `.gcno` counts, `.gcov` reports uploaded as an artifact.
- `quality`: `make format-check`, `make tidy`, and `make werror`.
- `fuzzing`: `make fuzz FUZZ_CC=clang FUZZ_TIME=60`.
- `package-consumer`: installs the library and builds and runs the C and C++ consumers.
- `linux-32-bit`: Ubuntu `gcc-multilib`, `-m32`, tests and stress.

Windows MSVC, macOS Clang, 32-bit Linux, and Clang ThreadSanitizer are verified by the CI workflow on GitHub-hosted runners, not on the development machine.
