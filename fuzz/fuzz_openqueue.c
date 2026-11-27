#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "openqueue.h"

#define FUZZ_MAX_CAPACITY 128u
#define FUZZ_MAX_OPERATIONS 2048u

static unsigned char fuzz_payloads[256];

static const size_t capacity_requests[] = {
    2, 3, 4, 5, 7, 8, 63, 64, 65, 127, 128,
};

#define FUZZ_CHECK(condition)                                               \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "fuzz check failed: %s at %s:%d\n", #condition, \
                    __FILE__, __LINE__);                                    \
            abort();                                                        \
        }                                                                   \
    } while (0)

static size_t expected_capacity(size_t requested)
{
    size_t capacity = 2;
    while (capacity < requested) {
        capacity *= 2;
    }
    return capacity;
}

static size_t take_byte(const uint8_t *data, size_t size, size_t *position)
{
    if (*position >= size) {
        return 0;
    }
    return data[(*position)++];
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size == 0) {
        return 0;
    }

    FUZZ_CHECK(oq_capacity(NULL) == 0);
    FUZZ_CHECK(oq_size(NULL) == 0);
    FUZZ_CHECK(oq_try_push(NULL, &fuzz_payloads[0]) == OQ_INVALID_ARGUMENT);
    void *null_out = &fuzz_payloads[0];
    FUZZ_CHECK(oq_try_pop(NULL, &null_out) == OQ_INVALID_ARGUMENT);
    FUZZ_CHECK(null_out == &fuzz_payloads[0]);

    struct openqueue *invalid_queue = NULL;
    FUZZ_CHECK(oq_create(1, &invalid_queue) == OQ_INVALID_ARGUMENT);
    FUZZ_CHECK(invalid_queue == NULL);

    size_t requested =
        capacity_requests[data[0] % (sizeof(capacity_requests) /
                                     sizeof(capacity_requests[0]))];
    size_t capacity = expected_capacity(requested);

    struct openqueue *queue = NULL;
    FUZZ_CHECK(oq_create(requested, &queue) == OQ_OK);
    FUZZ_CHECK(queue != NULL);
    FUZZ_CHECK(oq_capacity(queue) == capacity);

    void *model[FUZZ_MAX_CAPACITY];
    size_t model_head = 0;
    size_t model_count = 0;
    size_t position = 1;

    for (size_t operation = 0;
         position < size && operation < FUZZ_MAX_OPERATIONS; operation++) {
        unsigned op = (unsigned)(take_byte(data, size, &position) % 8u);

        if (op < 4) {
            unsigned char selector =
                (unsigned char)take_byte(data, size, &position);
            void *item = (op == 3 && (selector & 1u) != 0)
                             ? NULL
                             : &fuzz_payloads[selector];
            enum oq_status status = oq_try_push(queue, item);
            if (model_count < capacity) {
                FUZZ_CHECK(status == OQ_OK);
                size_t index = (model_head + model_count) % capacity;
                model[index] = item;
                model_count++;
            } else {
                FUZZ_CHECK(status == OQ_FULL);
            }
        } else if (op < 6) {
            unsigned char sentinel_storage = 0;
            void *sentinel = &sentinel_storage;
            void *out = sentinel;
            enum oq_status status = oq_try_pop(queue, &out);
            if (model_count == 0) {
                FUZZ_CHECK(status == OQ_EMPTY);
                FUZZ_CHECK(out == sentinel);
            } else {
                FUZZ_CHECK(status == OQ_OK);
                FUZZ_CHECK(out == model[model_head]);
                model_head = (model_head + 1) % capacity;
                model_count--;
            }
        } else if (op == 6) {
            FUZZ_CHECK(oq_capacity(queue) == capacity);
            FUZZ_CHECK(oq_size(queue) == model_count);
            FUZZ_CHECK(oq_try_pop(queue, NULL) == OQ_INVALID_ARGUMENT);
        } else {
            struct openqueue *overflow_queue = NULL;
            FUZZ_CHECK(oq_create(SIZE_MAX, &overflow_queue) ==
                       OQ_CAPACITY_OVERFLOW);
            FUZZ_CHECK(overflow_queue == NULL);
        }

        FUZZ_CHECK(oq_size(queue) == model_count);
        FUZZ_CHECK(oq_size(queue) <= capacity);
    }

    while (model_count > 0) {
        unsigned char sentinel_storage = 0;
        void *sentinel = &sentinel_storage;
        void *out = sentinel;
        FUZZ_CHECK(oq_try_pop(queue, &out) == OQ_OK);
        FUZZ_CHECK(out == model[model_head]);
        model_head = (model_head + 1) % capacity;
        model_count--;
        FUZZ_CHECK(oq_size(queue) == model_count);
    }

    unsigned char sentinel_storage = 0;
    void *out = &sentinel_storage;
    FUZZ_CHECK(oq_try_pop(queue, &out) == OQ_EMPTY);
    FUZZ_CHECK(out == &sentinel_storage);
    FUZZ_CHECK(oq_size(queue) == 0);
    FUZZ_CHECK(oq_capacity(queue) == capacity);

    oq_destroy(queue);
    return 0;
}
