#ifndef OPENQUEUE_ATOMIC_H
#define OPENQUEUE_ATOMIC_H

#include <stddef.h>

/*
 * Internal atomics adapter for the monotonic size_t counters.
 * GCC and Clang use C11 <stdatomic.h>. MSVC uses Interlocked intrinsics,
 * whose full-barrier semantics are stronger than the acquire/release
 * operations required by the queue. This header is not installed.
 */

#include <stdatomic.h>

typedef _Atomic size_t oq_atomic_size_t;

static inline void oq_atomic_init_size(oq_atomic_size_t *object, size_t value)
{
    atomic_init(object, value);
}

static inline size_t oq_atomic_load_relaxed(const oq_atomic_size_t *object)
{
    return atomic_load_explicit(object, memory_order_relaxed);
}

static inline size_t oq_atomic_load_acquire(const oq_atomic_size_t *object)
{
    return atomic_load_explicit(object, memory_order_acquire);
}

static inline void oq_atomic_store_release(oq_atomic_size_t *object,
                                           size_t value)
{
    atomic_store_explicit(object, value, memory_order_release);
}


#endif
