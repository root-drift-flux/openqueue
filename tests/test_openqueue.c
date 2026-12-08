#ifdef NDEBUG
#undef NDEBUG
#endif /* NDEBUG */
#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openqueue_internal.h"

static uint32_t current_seed;

#define REQUIRE(condition)                                                    \
    do {                                                                      \
        if (!(condition)) {                                                   \
            fprintf(stderr,                                                   \
                    "unit test failed (seed 0x%08" PRIx32 "): %s at %s:%d\n", \
                    current_seed, #condition, __FILE__, __LINE__);            \
            abort();                                                          \
        }                                                                     \
    } while (0)

static unsigned char payloads[128];

static void *payload(size_t index)
{
    return &payloads[index % sizeof(payloads)];
}

/* Builds an out-of-range status value without casting an invalid enum. */
static enum oq_status unknown_status(void)
{
    unsigned value = 99;
    enum oq_status status = OQ_OK;
    memcpy(&status, &value, sizeof(status));
    return status;
}

static uint32_t next_random(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void test_status_strings(void)
{
    assert(strcmp(oq_status_string(OQ_OK), "ok") == 0);
    assert(strcmp(oq_status_string(OQ_EMPTY), "empty") == 0);
    assert(strcmp(oq_status_string(OQ_FULL), "full") == 0);
    assert(strcmp(oq_status_string(OQ_INVALID_ARGUMENT), "invalid argument") ==
           0);
    assert(strcmp(oq_status_string(OQ_OUT_OF_MEMORY), "out of memory") == 0);
    assert(strcmp(oq_status_string(OQ_CAPACITY_OVERFLOW),
                  "capacity overflow") == 0);
    assert(strcmp(oq_status_string(unknown_status()), "unknown status") == 0);
}

static void test_create_invalid_arguments(void)
{
    struct openqueue *queue = (struct openqueue *)&queue;
    assert(oq_create(4, NULL) == OQ_INVALID_ARGUMENT);

    assert(oq_create(0, &queue) == OQ_INVALID_ARGUMENT);
    assert(queue == NULL);

    queue = (struct openqueue *)&queue;
    assert(oq_create(1, &queue) == OQ_INVALID_ARGUMENT);
    assert(queue == NULL);

    assert(oq_create(2, &queue) == OQ_OK);
    assert(queue != NULL);
    assert(oq_capacity(queue) == 2);
    oq_destroy(queue);
    oq_destroy(NULL);
}

static void test_capacity_rounding(void)
{
    static const struct {
        size_t requested;
        size_t actual;
    } cases[] = {
        { 2, 2 },     { 3, 4 },     { 4, 4 },       { 5, 8 },
        { 63, 64 },   { 64, 64 },   { 65, 128 },    { 127, 128 },
        { 128, 128 }, { 129, 256 }, { 1024, 1024 }, { 1025, 2048 },
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        struct openqueue *queue = NULL;
        assert(oq_create(cases[i].requested, &queue) == OQ_OK);
        assert(queue != NULL);
        assert(oq_capacity(queue) == cases[i].actual);
        assert(oq_size(queue) == 0);
        void *out = payload(0);
        assert(oq_try_pop(queue, &out) == OQ_EMPTY);
        assert(out == payload(0));
        oq_destroy(queue);
    }
}

static void test_capacity_overflow(void)
{
    struct openqueue *queue = (struct openqueue *)&queue;
    assert(oq_create(SIZE_MAX, &queue) == OQ_CAPACITY_OVERFLOW);
    assert(queue == NULL);

    queue = (struct openqueue *)&queue;
    assert(oq_create(SIZE_MAX / 2 + 2, &queue) == OQ_CAPACITY_OVERFLOW);
    assert(queue == NULL);

    queue = (struct openqueue *)&queue;
    assert(oq_create(SIZE_MAX / 4, &queue) == OQ_CAPACITY_OVERFLOW);
    assert(queue == NULL);
}

static void test_allocation_failure_cleanup(void)
{
    unsigned failures = 0;
    for (size_t fail_after = 0; fail_after < 8; fail_after++) {
        oq_test_fail_allocation_after(fail_after);
        struct openqueue *queue = NULL;
        enum oq_status status = oq_create(4, &queue);
        oq_test_allow_all_allocations();

        if (status == OQ_OK) {
            assert(queue != NULL);
            assert(oq_capacity(queue) == 4);
            oq_destroy(queue);
            break;
        }
        assert(status == OQ_OUT_OF_MEMORY);
        assert(queue == NULL);
        failures++;
    }
    assert(failures == 2);

    oq_test_allow_all_allocations();
    struct openqueue *queue = NULL;
    assert(oq_create(4, &queue) == OQ_OK);
    assert(queue != NULL);
    oq_destroy(queue);
}

static void test_null_arguments(void)
{
    assert(oq_capacity(NULL) == 0);
    assert(oq_size(NULL) == 0);
    assert(oq_try_push(NULL, payload(0)) == OQ_INVALID_ARGUMENT);
    void *out = payload(0);
    assert(oq_try_pop(NULL, &out) == OQ_INVALID_ARGUMENT);
    assert(out == payload(0));

    struct openqueue *queue = NULL;
    assert(oq_create(4, &queue) == OQ_OK);
    assert(oq_try_pop(queue, NULL) == OQ_INVALID_ARGUMENT);
    assert(oq_try_push(queue, payload(1)) == OQ_OK);
    assert(oq_size(queue) == 1);
    assert(oq_try_pop(queue, NULL) == OQ_INVALID_ARGUMENT);
    assert(oq_size(queue) == 1);
    assert(oq_try_pop(queue, &out) == OQ_OK);
    assert(out == payload(1));
    oq_destroy(queue);
}

static void test_push_pop_fifo_and_null(void)
{
    struct openqueue *queue = NULL;
    assert(oq_create(4, &queue) == OQ_OK);

    void *out = payload(0);
    assert(oq_try_pop(queue, &out) == OQ_EMPTY);
    assert(out == payload(0));
    assert(oq_size(queue) == 0);

    assert(oq_try_push(queue, payload(1)) == OQ_OK);
    assert(oq_size(queue) == 1);
    assert(oq_try_push(queue, NULL) == OQ_OK);
    assert(oq_size(queue) == 2);
    assert(oq_try_push(queue, payload(3)) == OQ_OK);
    assert(oq_size(queue) == 3);
    assert(oq_try_push(queue, payload(4)) == OQ_OK);
    assert(oq_size(queue) == 4);

    assert(oq_try_push(queue, payload(5)) == OQ_FULL);
    assert(oq_size(queue) == 4);

    assert(oq_try_pop(queue, &out) == OQ_OK);
    assert(out == payload(1));
    assert(oq_size(queue) == 3);

    out = payload(9);
    assert(oq_try_pop(queue, &out) == OQ_OK);
    assert(out == NULL);
    assert(oq_size(queue) == 2);

    assert(oq_try_push(queue, payload(6)) == OQ_OK);
    assert(oq_size(queue) == 3);

    assert(oq_try_pop(queue, &out) == OQ_OK);
    assert(out == payload(3));
    assert(oq_try_pop(queue, &out) == OQ_OK);
    assert(out == payload(4));
    assert(oq_try_pop(queue, &out) == OQ_OK);
    assert(out == payload(6));
    assert(oq_size(queue) == 0);

    out = payload(11);
    assert(oq_try_pop(queue, &out) == OQ_EMPTY);
    assert(out == payload(11));

    oq_destroy(queue);
}

static void test_single_null_item(void)
{
    struct openqueue *queue = NULL;
    assert(oq_create(2, &queue) == OQ_OK);
    assert(oq_try_push(queue, NULL) == OQ_OK);
    assert(oq_size(queue) == 1);
    void *out = payload(0);
    assert(oq_try_pop(queue, &out) == OQ_OK);
    assert(out == NULL);
    assert(oq_size(queue) == 0);
    out = payload(1);
    assert(oq_try_pop(queue, &out) == OQ_EMPTY);
    assert(out == payload(1));
    oq_destroy(queue);
}

static void test_wrap_around(void)
{
    static const size_t capacities[] = { 2, 4, 64 };

    for (size_t c = 0; c < sizeof(capacities) / sizeof(capacities[0]); c++) {
        struct openqueue *queue = NULL;
        assert(oq_create(capacities[c], &queue) == OQ_OK);
        size_t capacity = oq_capacity(queue);
        assert(capacity == capacities[c]);

        size_t rounds = capacity == 2 ? 1000 : 200;
        for (size_t round = 0; round < rounds; round++) {
            for (size_t i = 0; i < capacity; i++) {
                void *item = payload(round + i);
                assert(oq_try_push(queue, item) == OQ_OK);
                assert(oq_size(queue) == i + 1);
            }
            assert(oq_size(queue) == capacity);
            assert(oq_try_push(queue, payload(127)) == OQ_FULL);
            assert(oq_size(queue) == capacity);

            for (size_t i = 0; i < capacity; i++) {
                void *out = NULL;
                void *expected = payload(round + i);
                assert(oq_try_pop(queue, &out) == OQ_OK);
                assert(out == expected);
                assert(oq_size(queue) == capacity - i - 1);
            }
            void *out = payload(99);
            assert(oq_try_pop(queue, &out) == OQ_EMPTY);
            assert(out == payload(99));
            assert(oq_size(queue) == 0);
        }
        oq_destroy(queue);
    }
}

static void test_counter_wrap_near_max(void)
{
    static const size_t capacities[] = { 2, 4, 64 };

    for (size_t c = 0; c < sizeof(capacities) / sizeof(capacities[0]); c++) {
        size_t capacity = capacities[c];
        /* Each offset is below capacity, so the counters cross SIZE_MAX. */
        size_t offsets[] = { 0, 1, capacity / 2, capacity - 1 };

        for (size_t o = 0; o < sizeof(offsets) / sizeof(offsets[0]); o++) {
            struct openqueue *queue = NULL;
            assert(oq_create(capacity, &queue) == OQ_OK);
            oq_test_set_counters(queue, SIZE_MAX - offsets[o],
                                 SIZE_MAX - offsets[o]);
            assert(oq_size(queue) == 0);

            for (size_t round = 0; round < 3; round++) {
                void *sentinel = payload(127);
                void *out = sentinel;
                assert(oq_try_pop(queue, &out) == OQ_EMPTY);
                assert(out == sentinel);
                assert(oq_size(queue) == 0);

                for (size_t i = 0; i < capacity; i++) {
                    void *item = payload(round * capacity + i);
                    assert(oq_try_push(queue, item) == OQ_OK);
                    assert(oq_size(queue) == i + 1);
                }
                assert(oq_try_push(queue, payload(127)) == OQ_FULL);
                assert(oq_size(queue) == capacity);

                for (size_t i = 0; i < capacity; i++) {
                    void *item = NULL;
                    assert(oq_try_pop(queue, &item) == OQ_OK);
                    assert(item == payload(round * capacity + i));
                    assert(oq_size(queue) == capacity - i - 1);
                }
            }
            oq_destroy(queue);
        }
    }
}

static void test_push_fails_closed_when_counters_exceed_capacity(void)
{
    struct openqueue *queue = NULL;
    assert(oq_create(4, &queue) == OQ_OK);

    /* Inconsistent state: head ahead of tail by more than capacity. */
    oq_test_set_counters(queue, 5, 0);
    assert(oq_size(queue) == 4);
    assert(oq_try_push(queue, payload(1)) == OQ_FULL);
    assert(oq_size(queue) == 4);

    oq_destroy(queue);
}

static void test_destroy_leaves_items_owned_by_caller(void)
{
    int *first = malloc(sizeof(*first));
    int *second = malloc(sizeof(*second));
    assert(first != NULL && second != NULL);
    *first = 11;
    *second = 22;

    struct openqueue *queue = NULL;
    assert(oq_create(4, &queue) == OQ_OK);
    assert(oq_try_push(queue, first) == OQ_OK);
    assert(oq_try_push(queue, second) == OQ_OK);
    oq_destroy(queue);

    /*
     * The queue never owns the items, so destroy must not free them. If it
     * did, these reads and the free below are use-after-free or double-free
     * errors under AddressSanitizer or Valgrind.
     */
    assert(*first == 11 && *second == 22);
    free(first);
    free(second);
}

static void test_size_snapshot_single_thread(void)
{
    struct openqueue *queue = NULL;
    assert(oq_create(8, &queue) == OQ_OK);
    assert(oq_size(queue) == 0);

    for (size_t i = 0; i < 8; i++) {
        assert(oq_try_push(queue, payload(i)) == OQ_OK);
        assert(oq_size(queue) == i + 1);
    }
    assert(oq_size(queue) == 8);

    for (size_t i = 0; i < 4; i++) {
        void *out = NULL;
        assert(oq_try_pop(queue, &out) == OQ_OK);
        assert(oq_size(queue) == 7 - i);
    }
    assert(oq_try_push(queue, payload(20)) == OQ_OK);
    assert(oq_size(queue) == 5);
    assert(oq_try_push(queue, payload(21)) == OQ_OK);
    assert(oq_size(queue) == 6);

    while (oq_size(queue) != 0) {
        void *out = NULL;
        assert(oq_try_pop(queue, &out) == OQ_OK);
    }
    oq_destroy(queue);
}

static void test_random_model(uint32_t seed, size_t counter_start)
{
    enum { MODEL_CAPACITY = 64, STEPS = 20000 };
    void *model[MODEL_CAPACITY];
    size_t model_count = 0;

    current_seed = seed;
    struct openqueue *queue = NULL;
    REQUIRE(oq_create(MODEL_CAPACITY, &queue) == OQ_OK);
    REQUIRE(oq_capacity(queue) == MODEL_CAPACITY);
    oq_test_set_counters(queue, counter_start, counter_start);

    uint32_t state = seed;
    for (int step = 0; step < STEPS; step++) {
        uint32_t operation = next_random(&state) % 10;

        if (operation < 5) {
            void *item = (next_random(&state) % 11 == 0)
                             ? NULL
                             : payload(next_random(&state));
            enum oq_status status = oq_try_push(queue, item);
            if (model_count < MODEL_CAPACITY) {
                REQUIRE(status == OQ_OK);
                model[model_count++] = item;
            } else {
                REQUIRE(status == OQ_FULL);
            }
        } else if (operation < 9) {
            void *sentinel = payload(127);
            void *out = sentinel;
            enum oq_status status = oq_try_pop(queue, &out);
            if (model_count == 0) {
                REQUIRE(status == OQ_EMPTY);
                REQUIRE(out == sentinel);
            } else {
                REQUIRE(status == OQ_OK);
                REQUIRE(out == model[0]);
                model_count--;
                if (model_count > 0) {
                    memmove((void *)&model[0], (const void *)&model[1],
                            model_count * sizeof(model[0]));
                }
            }
        } else {
            REQUIRE(oq_size(queue) == model_count);
        }

        REQUIRE(oq_size(queue) == model_count);
        REQUIRE(oq_size(queue) <= MODEL_CAPACITY);
    }

    while (model_count > 0) {
        void *out = NULL;
        REQUIRE(oq_try_pop(queue, &out) == OQ_OK);
        REQUIRE(out == model[0]);
        model_count--;
        if (model_count > 0) {
            memmove((void *)&model[0], (const void *)&model[1],
                    model_count * sizeof(model[0]));
        }
    }
    void *out = payload(0);
    REQUIRE(oq_try_pop(queue, &out) == OQ_EMPTY);
    REQUIRE(out == payload(0));
    REQUIRE(oq_size(queue) == 0);
    oq_destroy(queue);
}

int main(void)
{
    test_status_strings();
    test_create_invalid_arguments();
    test_capacity_rounding();
    test_capacity_overflow();
    test_allocation_failure_cleanup();
    test_null_arguments();
    test_push_pop_fifo_and_null();
    test_single_null_item();
    test_wrap_around();
    test_counter_wrap_near_max();
    test_push_fails_closed_when_counters_exceed_capacity();
    test_destroy_leaves_items_owned_by_caller();
    test_size_snapshot_single_thread();

    static const uint32_t seeds[] = { UINT32_C(0x6d2b79f5),
                                      UINT32_C(0x1b873593),
                                      UINT32_C(0x85ebca6b),
                                      UINT32_C(0x9e3779b9) };
    static const size_t counter_starts[] = { 0, SIZE_MAX - 7 };
    for (size_t i = 0; i < sizeof(seeds) / sizeof(seeds[0]); i++) {
        for (size_t s = 0;
             s < sizeof(counter_starts) / sizeof(counter_starts[0]); s++) {
            test_random_model(seeds[i], counter_starts[s]);
        }
    }

    puts("all openqueue tests passed");
    return 0;
}
