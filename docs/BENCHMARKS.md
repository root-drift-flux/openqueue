# Benchmarks

`bench/bench_openqueue.c` measures single-producer, single-consumer throughput of openqueue and compares it with a mutex-protected ring buffer of the same capacity. The baseline exists only in the benchmark source. It is not part of the library.

## Methodology

Each benchmark transfers 1,000,000 pointers from one producer thread to one consumer thread:

- Capacity 64 and capacity 65536, for both openqueue and the mutex baseline.
- The queue and the payload array are created before timing starts. The timed region covers creating and joining the two threads, and all transfers.
- The producer pushes the addresses of a payload array in order. The consumer pops each item and fails the run if it does not match the expected address at that position.
- A thread that cannot make progress yields after 64 consecutive failed attempts. Neither side blocks on a lock or condition variable in the openqueue benchmark.
- The mutex baseline locks one `pthread_mutex` or Win32 `CRITICAL_SECTION` around each push and each pop. It uses the same ring layout, capacity, and operation count.
- Each benchmark is run `runs` times. The reported time is the median, and `ns_per_op` and `ops_per_sec` are computed from it. `operations` is the number of items transferred. Each item is one push and one pop.
- The runner prints the compiler description and whether optimization is enabled. The runner accepts one run-count argument from 1 to 100 and defaults to 5.

Raw commands used to produce the results below:

```sh
make bench BENCH_RUNS=5                  # sample 1
make bench_openqueue && ./bench_openqueue 5   # samples 2 and 3
```

The Makefile builds the benchmark with `-std=c11 -Wall -Wextra -Wpedantic -O2 -g`. The CMake Release configuration builds it with the compiler's Release flags. The CTest smoke test `openqueue_bench_smoke` runs `openqueue_bench 1` and is not a measurement.

## Environment

- CPU: Intel Core Ultra 7 256V, 8 logical CPUs reported by `nproc`
- OS: Linux 6.18.48-gentoo-llvm, x86_64, musl libc
- Compiler: GCC 15.3.0 (Gentoo Hardened 15.3.0 p8), `-O2`, optimization enabled
- Date: 2026-12-28

The machine was not isolated for benchmarking. No CPU pinning, frequency locking, or other load control was applied. Each sample is one invocation of the runner, and each invocation takes the median of five runs.

## Recorded results

All values are from real runs on this machine. Times are per run, the median of five.

Sample 1, `make bench BENCH_RUNS=5`:

| Benchmark | Median ms | Operations | ns/op | ops/s |
| --- | ---: | ---: | ---: | ---: |
| `spsc_capacity_64` | 56.453 | 1,000,000 | 56.45 | 17,713,704 |
| `mutex_capacity_64` | 692.873 | 1,000,000 | 692.87 | 1,443,266 |
| `spsc_capacity_65536` | 34.737 | 1,000,000 | 34.74 | 28,787,854 |
| `mutex_capacity_65536` | 383.996 | 1,000,000 | 384.00 | 2,604,190 |

Sample 2, `./bench_openqueue 5`:

| Benchmark | Median ms | Operations | ns/op | ops/s |
| --- | ---: | ---: | ---: | ---: |
| `spsc_capacity_64` | 71.561 | 1,000,000 | 71.56 | 13,974,073 |
| `mutex_capacity_64` | 661.599 | 1,000,000 | 661.60 | 1,511,489 |
| `spsc_capacity_65536` | 27.017 | 1,000,000 | 27.02 | 37,013,899 |
| `mutex_capacity_65536` | 432.399 | 1,000,000 | 432.40 | 2,312,679 |

Sample 3, `./bench_openqueue 5`:

| Benchmark | Median ms | Operations | ns/op | ops/s |
| --- | ---: | ---: | ---: | ---: |
| `spsc_capacity_64` | 46.878 | 1,000,000 | 46.88 | 21,332,140 |
| `mutex_capacity_64` | 532.711 | 1,000,000 | 532.71 | 1,877,191 |
| `spsc_capacity_65536` | 32.439 | 1,000,000 | 32.44 | 30,827,324 |
| `mutex_capacity_65536` | 346.938 | 1,000,000 | 346.94 | 2,882,358 |

Across the three samples:

| Benchmark | ns/op range |
| --- | --- |
| `spsc_capacity_64` | 46.88 to 71.56 |
| `mutex_capacity_64` | 532.71 to 692.87 |
| `spsc_capacity_65536` | 27.02 to 34.74 |
| `mutex_capacity_65536` | 346.94 to 432.40 |

Within each sample, the mutex baseline took 9.2 to 16.0 times as many nanoseconds per item as openqueue. Sample 1 gave 12.3 at capacity 64 and 11.1 at capacity 65536. Sample 2 gave 9.2 and 16.0. Sample 3 gave 11.4 and 10.7.

## Interpretation

- These numbers compare openqueue with one mutex-protected ring on this machine. They do not rank openqueue against other lock-free queues.
- The run-to-run spread is large, especially for the mutex baseline. Use the ranges, not any single sample.
- Thread creation and joining are inside the timed region. For 1,000,000 items this cost is small but not zero.
- The benchmark does not measure latency, wakeup cost, or behavior under contention from other processes.
- The benchmark was not run with Clang or on Windows or macOS. Those numbers are not recorded.
