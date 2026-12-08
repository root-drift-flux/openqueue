#ifndef OPENQUEUE_ATOMIC_H
#define OPENQUEUE_ATOMIC_H

#include <stddef.h>

/*
 * Internal atomics adapter for the monotonic size_t counters.
 * GCC and Clang use C11 <stdatomic.h>. MSVC uses Interlocked intrinsics,
 * whose full-barrier semantics are stronger than the acquire/release
 * operations required by the queue. This header is not installed.
 */
#if defined(_MSC_VER) && !defined(__clang__)

#include <intrin.h>

#if defined(_WIN64)
typedef volatile __int64 oq_atomic_size_t;
_Static_assert(sizeof(size_t) == sizeof(__int64),
               "openqueue requires 64-bit size_t on 64-bit MSVC");

static __forceinline void oq_atomic_init_size(oq_atomic_size_t *object,
                                              size_t value)
{
    (void)_InterlockedExchange64(object, (__int64)value);
}

static __forceinline size_t
oq_atomic_load_relaxed(const oq_atomic_size_t *object)
{
    return (size_t)_InterlockedCompareExchange64((volatile __int64 *)object, 0,
                                                 0);
}

static __forceinline size_t
oq_atomic_load_acquire(const oq_atomic_size_t *object)
{
    return (size_t)_InterlockedCompareExchange64((volatile __int64 *)object, 0,
                                                 0);
}

static __forceinline void oq_atomic_store_release(oq_atomic_size_t *object,
                                                  size_t value)
{
    (void)_InterlockedExchange64(object, (__int64)value);
}
#else
typedef volatile long oq_atomic_size_t;
_Static_assert(sizeof(size_t) == sizeof(long),
               "openqueue requires 32-bit size_t on 32-bit MSVC");

static __forceinline void oq_atomic_init_size(oq_atomic_size_t *object,
                                              size_t value)
{
    (void)_InterlockedExchange(object, (long)value);
}

static __forceinline size_t
oq_atomic_load_relaxed(const oq_atomic_size_t *object)
{
    return (size_t)_InterlockedCompareExchange((volatile long *)object, 0, 0);
}

static __forceinline size_t
oq_atomic_load_acquire(const oq_atomic_size_t *object)
{
    return (size_t)_InterlockedCompareExchange((volatile long *)object, 0, 0);
}

static __forceinline void oq_atomic_store_release(oq_atomic_size_t *object,
                                                  size_t value)
{
    (void)_InterlockedExchange(object, (long)value);
}
#endif /* _WIN64 */

#else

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

#endif /* _MSC_VER */

#endif
