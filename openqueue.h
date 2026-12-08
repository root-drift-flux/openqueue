#ifndef OPENQUEUE_H
#define OPENQUEUE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* Opaque bounded single-producer/single-consumer pointer queue. */
struct openqueue;

enum oq_status {
    OQ_OK = 0,
    OQ_EMPTY = 1,
    OQ_FULL = 2,
    OQ_INVALID_ARGUMENT = -1,
    OQ_OUT_OF_MEMORY = -2,
    OQ_CAPACITY_OVERFLOW = -3
};

/* Returns a stable string for a status value, or "unknown status". */
const char *oq_status_string(enum oq_status status);

/*
 * Creates a queue with the smallest power-of-two capacity greater than or
 * equal to requested_capacity. requested_capacity must be at least 2.
 * On success writes the new queue to *out_queue and returns OQ_OK.
 * Returns OQ_INVALID_ARGUMENT when out_queue is NULL or requested_capacity is
 * less than 2, OQ_CAPACITY_OVERFLOW when rounding or allocation arithmetic
 * overflows, and OQ_OUT_OF_MEMORY when allocation fails.
 * When out_queue is non-NULL, *out_queue is set to NULL on failure.
 */
enum oq_status oq_create(size_t requested_capacity,
                         struct openqueue **out_queue);

/*
 * Releases the queue and its slot storage. Passing NULL is allowed.
 * The queue must not be used by any producer or consumer concurrently with
 * destruction.
 */
void oq_destroy(struct openqueue *queue);

/*
 * Attempts to append item at the producer end. item may be NULL.
 * Returns OQ_OK on success, OQ_FULL without modifying the queue when full,
 * and OQ_INVALID_ARGUMENT when queue is NULL.
 * Only the single producer thread may call this function.
 */
enum oq_status oq_try_push(struct openqueue *queue, void *item);

/*
 * Attempts to remove the oldest item and store it in *out_item.
 * Returns OQ_OK on success, OQ_EMPTY without writing *out_item when empty,
 * and OQ_INVALID_ARGUMENT when queue or out_item is NULL.
 * Only the single consumer thread may call this function.
 */
enum oq_status oq_try_pop(struct openqueue *queue, void **out_item);

/* Returns the usable slot capacity, or 0 when queue is NULL. */
size_t oq_capacity(const struct openqueue *queue);

/*
 * Returns an approximate live element count from atomic snapshot loads.
 * The returned value is always between 0 and oq_capacity(queue). It is exact
 * with no concurrent producer or consumer, but must not be used for
 * synchronization decisions. Returns 0 when queue is NULL.
 */
size_t oq_size(const struct openqueue *queue);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif
