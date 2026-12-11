# Design

openqueue is a bounded single-producer/single-consumer (SPSC) queue of `void *` values. This document describes the representation, the invariants the code maintains, the memory ordering argument, and the tradeoffs.

## Contract

- Exactly one thread may call `oq_try_push` on a queue. Exactly one thread may call `oq_try_pop`. The two threads may be different, or the same thread may call both sequentially.
- The producer and consumer must not call each other's operation.
- `oq_destroy` must not overlap any operation on the queue.
- `oq_capacity` and `oq_size` are read-only and may be called from either thread. `oq_size` is an approximate diagnostic and must not drive synchronization decisions.
- Any other concurrent use requires external synchronization.

The library contains no mutexes and no hidden global mutable state. In normal builds it has no global state at all. Only builds with `OPENQUEUE_TESTING` define allocation-failure hooks.

## Representation

```c
struct openqueue {
    void **slots;
    size_t capacity;
    size_t mask;                   /* capacity - 1 */
    unsigned char producer_padding[64];
    oq_atomic_size_t head;         /* written only by the producer */
    unsigned char middle_padding[64];
    oq_atomic_size_t tail;         /* written only by the consumer */
    unsigned char consumer_padding[64];
};
```

`head` counts items ever pushed. `tail` counts items ever popped. Both are monotonic `size_t` counters that are never reduced modulo the capacity. The slot for counter value `n` is `slots[n & mask]`.

The padding arrays are a best-effort attempt to keep the producer-owned and consumer-owned counters on different cache lines. They do not guarantee alignment, because the struct is allocated with `malloc`. Portable alignment attributes are deliberately not used.

The number of items in the queue is `head - tail`.

## Capacity rounding

`oq_create` computes the smallest power of two that is at least `requested_capacity`, starting from 2:

- The requested value must be at least 2. Smaller values return `OQ_INVALID_ARGUMENT`.
- If the value to double is greater than `SIZE_MAX / 2`, doubling is not representable and the call returns `OQ_CAPACITY_OVERFLOW`.
- The final capacity must not exceed `SIZE_MAX / sizeof(void *)`, so the slot array size cannot overflow.

On a 64-bit target the largest capacity is 2^60. On a 32-bit target it is 2^29. Larger requests return `OQ_CAPACITY_OVERFLOW`. Requests within range that exceed available memory return `OQ_OUT_OF_MEMORY`.

Allocation makes two `malloc` calls: one for the queue header and one for the slot array. If the second fails, the first is freed before returning. Every failure path leaves `*out_queue` set to `NULL`.

## Operations

`oq_try_push(queue, item)`:

1. Load `head` with relaxed ordering. The producer is its only writer, so it sees its own latest value.
2. Load `tail` with acquire ordering.
3. If `head - tail >= capacity`, return `OQ_FULL` without writing anything. In correct use the difference never exceeds capacity, so the comparison also fails closed if the counters are inconsistent.
4. Store `item` into `slots[head & mask]`.
5. Store `head + 1` with release ordering. Return `OQ_OK`.

`oq_try_pop(queue, out_item)`:

1. Load `tail` with relaxed ordering. The consumer is its only writer.
2. Load `head` with acquire ordering.
3. If `head == tail`, return `OQ_EMPTY` without writing `*out_item`.
4. Read `slots[tail & mask]` into a local, clear the slot to `NULL`, and write the local to `*out_item`. The clear happens before the tail store so the producer never sees a stale pointer and a popped item is not retained in queue memory.
5. Store `tail + 1` with release ordering. Return `OQ_OK`.

Neither operation allocates or takes a lock. Each does a bounded amount of work.

## Memory ordering

The two release/acquire pairs carry all of the synchronization.

**Publication (producer to consumer).** The producer writes the slot, then performs a release store to `head`. The consumer's acquire load of `head` that observes the new value synchronizes with that store. So the slot write happens before the consumer's read of the slot. The consumer never reads a slot that has not been published.

**Reclamation (consumer to producer).** The consumer reads the slot, then performs a release store to `tail`. The producer's acquire load of `tail` that observes the new value synchronizes with that store. So the consumer's read happens before the producer's next write to the same slot. The producer never overwrites a slot the consumer is still reading.

**Why relaxed loads are enough for the owner's own counter.** Each thread is the only writer of its counter. A thread's relaxed load of its own counter always returns the value it last stored, so no ordering is needed for it. The other counter is always loaded with acquire ordering.

**Why `oq_size` is only approximate.** `oq_size` loads `tail` then `head`, both relaxed, from any thread. Relaxed loads of two different atomics give no ordering guarantee between them. A concurrent caller can therefore see a combination that never existed at one instant. The result is clamped to the capacity, so it stays in the range `[0, capacity]`. It is exact only when no producer or consumer is running, which is how the stress harness checks it after joining its threads.

## Wraparound

The counters are unbounded in the mathematical sense and stored modulo `2^N`, where `N` is the bit width of `size_t`. The following argument shows that the code is correct across wraparound.

Let `H` and `T` be the true, unbounded counts, and `C` the capacity.

- `C` is a power of two no larger than `SIZE_MAX / sizeof(void *)`, so `C <= 2^(N-3)`. In particular `C` divides `2^N`.
- The producer increments `H` only when `H - T < C`. The consumer increments `T` only when `T < H`. So the invariant `0 <= H - T <= C` holds in the true integers at every instant.
- A stored value of `H - T` computed modulo `2^N` equals the true difference, because the true difference lies in `[0, C]` and therefore in `[0, 2^N)`. So `head - tail` with unsigned subtraction is exact, even after either counter wraps.
- The slot index `H mod C` equals `(H mod 2^N) & (C - 1)` because `C` divides `2^N`. The slot chosen for a given count is the same before and after wraparound.

Stale reads only make the result conservative. A producer that reads a stale `tail` underestimates free space and reports `OQ_FULL` early. A consumer that reads a stale `head` underestimates the items present and reports `OQ_EMPTY` early. Neither can read or write a slot it does not own.

## Error behavior

| Status | Returned when | Queue state |
| --- | --- | --- |
| `OQ_OK` | Operation succeeded | Changed as described |
| `OQ_EMPTY` | Pop found no items | Unchanged, `*out_item` not written |
| `OQ_FULL` | Push found no free slot | Unchanged |
| `OQ_INVALID_ARGUMENT` | A required pointer is `NULL`, or capacity is below 2 | Unchanged |
| `OQ_OUT_OF_MEMORY` | `malloc` failed during create | No queue returned |
| `OQ_CAPACITY_OVERFLOW` | Capacity rounding or size arithmetic overflowed | No queue returned |

`oq_create` sets `*out_queue` to `NULL` whenever it fails and the pointer is valid. `oq_destroy(NULL)` does nothing. `oq_capacity(NULL)` and `oq_size(NULL)` return 0.

## Atomics adapter

`openqueue_atomic.h` is an internal header that is not installed. It provides four operations on a `size_t` counter: initialization (`oq_atomic_init_size`), relaxed load (`oq_atomic_load_relaxed`), acquire load (`oq_atomic_load_acquire`), and release store (`oq_atomic_store_release`).

- GCC and Clang use `<stdatomic.h>` with `_Atomic size_t` and the matching `memory_order` values.
- C11 atomics are not available in every MSVC configuration, so the MSVC branch uses Interlocked intrinsics: `_InterlockedExchange` for stores and `_InterlockedCompareExchange` with zero for loads. Those are full barriers, which are stronger than the acquire and release operations required, so the ordering argument above still holds. The 64-bit and 32-bit MSVC branches are selected by the pointer width.
- The MSVC branches check the expected `size_t` width with `_Static_assert`.

No compiler-specific type appears in the public header.

## Tradeoffs

- **Fixed capacity.** Storage is allocated once. This keeps the hot path free of allocation and locks, and makes the full condition a simple subtraction. The cost is that the caller must choose a bound.
- **Power-of-two capacity.** Masking replaces modulo in the hot path. The cost is up to twice the requested storage.
- **Monotonic counters.** No slot needs a separate flag, and `oq_size` falls out of the subtraction. The cost is the wraparound argument above, which depends on `C` dividing `2^N`.
- **Pointer payloads only.** The queue never frees or copies elements. This keeps it generic and avoids ownership rules, at the cost of requiring the caller to manage object lifetime.
- **No blocking.** Callers that need to wait must spin, yield, or add their own signaling. The stress harness uses yields to avoid burning CPU.

## Fuzzing and concurrency

The libFuzzer harness drives a single thread through a generated operation stream. It checks FIFO order, full and empty statuses, `NULL` values, and `oq_size` against a reference model. Non-deterministic fuzzing cannot establish concurrent correctness, so that is covered separately by the deterministic multi-thread stress harness and by ThreadSanitizer. See [TESTING.md](TESTING.md).

## Non-goals

- MPMC, multi-consumer, or multi-producer use
- Blocking or condition-variable waits
- Priority ordering, work stealing, or thread pools
- Element ownership, copying, or destruction
- Dynamic resizing or arbitrary (non-power-of-two) capacity
- A lock-free allocator
- Concurrent destroy or reset
