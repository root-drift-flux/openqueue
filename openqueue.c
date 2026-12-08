#include <limits.h>
#include <stdint.h>
#include <stdlib.h>

#include "openqueue.h"
#include "openqueue_atomic.h"

#if CHAR_BIT != 8
#error "openqueue requires 8-bit bytes"
#endif /* CHAR_BIT */

#ifdef OPENQUEUE_TESTING
static int oq_test_failure_armed;
static size_t oq_test_successes_left;

void oq_test_fail_allocation_after(size_t successful_allocations)
{
    oq_test_failure_armed = 1;
    oq_test_successes_left = successful_allocations;
}

void oq_test_allow_all_allocations(void)
{
    oq_test_failure_armed = 0;
    oq_test_successes_left = 0;
}

static int oq_test_should_fail(void)
{
    if (!oq_test_failure_armed) {
        return 0;
    }
    if (oq_test_successes_left == 0) {
        oq_test_failure_armed = 0;
        return 1;
    }
    oq_test_successes_left--;
    return 0;
}

static void *oq_test_malloc(size_t size)
{
    return oq_test_should_fail() ? NULL : malloc(size);
}

#define OQ_MALLOC(size) oq_test_malloc(size)
#else
#define OQ_MALLOC(size) malloc(size)
#endif /* OPENQUEUE_TESTING */

#define OQ_FREE(ptr) free(ptr)

struct openqueue {
    void **slots;
    size_t capacity;
    size_t mask;
    /* Keeps head off the cache line of the immutable fields above. */
    unsigned char producer_padding[64];
    oq_atomic_size_t head;
    /* Separates the producer-owned head from the consumer-owned tail. */
    unsigned char middle_padding[64];
    oq_atomic_size_t tail;
    /* Keeps tail off the cache line of the next heap chunk. */
    unsigned char consumer_padding[64];
};

static enum oq_status round_capacity(size_t requested_capacity,
                                     size_t *out_capacity)
{
    size_t capacity = 2;

    while (capacity < requested_capacity) {
        if (capacity > SIZE_MAX / 2) {
            return OQ_CAPACITY_OVERFLOW;
        }
        capacity *= 2;
    }

    if (capacity > SIZE_MAX / sizeof(void *)) {
        return OQ_CAPACITY_OVERFLOW;
    }

    *out_capacity = capacity;
    return OQ_OK;
}

const char *oq_status_string(enum oq_status status)
{
    switch (status) {
    case OQ_OK:
        return "ok";
    case OQ_EMPTY:
        return "empty";
    case OQ_FULL:
        return "full";
    case OQ_INVALID_ARGUMENT:
        return "invalid argument";
    case OQ_OUT_OF_MEMORY:
        return "out of memory";
    case OQ_CAPACITY_OVERFLOW:
        return "capacity overflow";
    default:
        return "unknown status";
    }
}

enum oq_status oq_create(size_t requested_capacity,
                         struct openqueue **out_queue)
{
    if (out_queue == NULL) {
        return OQ_INVALID_ARGUMENT;
    }
    *out_queue = NULL;
    if (requested_capacity < 2) {
        return OQ_INVALID_ARGUMENT;
    }

    size_t capacity = 0;
    enum oq_status status = round_capacity(requested_capacity, &capacity);
    if (status != OQ_OK) {
        return status;
    }

    struct openqueue *queue = OQ_MALLOC(sizeof(*queue));
    if (queue == NULL) {
        return OQ_OUT_OF_MEMORY;
    }

    void **slots = (void **)OQ_MALLOC(capacity * sizeof(*slots));
    if (slots == NULL) {
        status = OQ_OUT_OF_MEMORY;
        goto free_queue;
    }

    queue->slots = slots;
    queue->capacity = capacity;
    queue->mask = capacity - 1;
    oq_atomic_init_size(&queue->head, 0);
    oq_atomic_init_size(&queue->tail, 0);
    *out_queue = queue;
    return OQ_OK;

free_queue:
    OQ_FREE(queue);
    return status;
}

void oq_destroy(struct openqueue *queue)
{
    if (queue == NULL) {
        return;
    }
    OQ_FREE((void *)queue->slots);
    OQ_FREE(queue);
}

enum oq_status oq_try_push(struct openqueue *queue, void *item)
{
    if (queue == NULL) {
        return OQ_INVALID_ARGUMENT;
    }

    /*
     * The producer is the only writer of head. Load it atomically so the
     * consumer's concurrent snapshot loads do not race with it. Reading tail
     * with acquire ordering pairs with the consumer's release store and
     * guarantees the consumer has finished reading the slot before reuse.
     */
    size_t head = oq_atomic_load_relaxed(&queue->head);
    size_t tail = oq_atomic_load_acquire(&queue->tail);
    /* In correct use the difference never exceeds capacity; >= fails closed. */
    if (head - tail >= queue->capacity) {
        return OQ_FULL;
    }

    queue->slots[head & queue->mask] = item;
    /* Publish the slot write before making the new head visible. */
    oq_atomic_store_release(&queue->head, head + 1);
    return OQ_OK;
}

enum oq_status oq_try_pop(struct openqueue *queue, void **out_item)
{
    if (queue == NULL || out_item == NULL) {
        return OQ_INVALID_ARGUMENT;
    }

    /*
     * The consumer is the only writer of tail. The acquire load of head pairs
     * with the producer's release store and makes the slot contents visible
     * before they are read.
     */
    size_t tail = oq_atomic_load_relaxed(&queue->tail);
    size_t head = oq_atomic_load_acquire(&queue->head);
    if (head == tail) {
        return OQ_EMPTY;
    }

    void *item = queue->slots[tail & queue->mask];
    *out_item = item;
    /* Release the slot only after its value has been copied out. */
    oq_atomic_store_release(&queue->tail, tail + 1);
    return OQ_OK;
}

size_t oq_capacity(const struct openqueue *queue)
{
    if (queue == NULL) {
        return 0;
    }
    return queue->capacity;
}

size_t oq_size(const struct openqueue *queue)
{
    if (queue == NULL) {
        return 0;
    }

    /*
     * The two loads are not one atomic snapshot. Load tail before head so a
     * concurrent run normally yields a nonnegative difference; clamp stale
     * combinations to the queue capacity.
     */
    size_t tail = oq_atomic_load_relaxed(&queue->tail);
    size_t head = oq_atomic_load_relaxed(&queue->head);
    size_t size = head - tail;
    if (size > queue->capacity) {
        size = queue->capacity;
    }
    return size;
}

#ifdef OPENQUEUE_TESTING
/*
 * Test-only: sets both counters to chosen values so tests can start near
 * SIZE_MAX or in an inconsistent state. The caller must not run this
 * concurrently with a producer or consumer.
 */
void oq_test_set_counters(struct openqueue *queue, size_t head, size_t tail)
{
    oq_atomic_init_size(&queue->head, head);
    oq_atomic_init_size(&queue->tail, tail);
}
#endif /* OPENQUEUE_TESTING */
