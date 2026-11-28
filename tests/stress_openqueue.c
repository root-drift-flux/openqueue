#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "openqueue.h"
#include "platform_thread.h"

#define STRESS_DEFAULT_OPERATIONS 1000000UL

static uint32_t active_seed;
static size_t active_operations;
static size_t active_capacity;
static const char *active_phase;

static void stress_fail(const char *message, const char *file, int line)
{
    fprintf(stderr,
            "stress test failed (seed 0x%08" PRIx32
            ", operations %zu, capacity %zu, phase %s): %s at %s:%d\n",
            active_seed, active_operations, active_capacity, active_phase,
            message, file, line);
    exit(EXIT_FAILURE);
}

#define CHECK(condition)                                 \
    do {                                                 \
        if (!(condition)) {                              \
            stress_fail(#condition, __FILE__, __LINE__); \
        }                                                \
    } while (0)

struct stress_context {
    struct openqueue *queue;
    void **payloads;
    size_t operations;
    uint32_t seed;
    size_t capacity;
    int null_pattern;
};

static uint32_t next_random(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static uint32_t mix_seed(uint32_t base, size_t capacity, unsigned tag)
{
    uint32_t value = base ^ ((uint32_t)capacity * UINT32_C(0x9e3779b9)) ^
                     ((uint32_t)tag * UINT32_C(0x85ebca6b));
    if (value == 0) {
        value = 1;
    }
    return value;
}

static void *expected_item(const struct stress_context *context, size_t index)
{
    if (context->null_pattern && index % 3 == 0) {
        return NULL;
    }
    return (void *)&context->payloads[index];
}

static void producer_thread(void *argument)
{
    struct stress_context *context = argument;
    uint32_t state = context->seed ^ UINT32_C(0xa511e9b3);
    if (state == 0) {
        state = 1;
    }

    for (size_t i = 0; i < context->operations; i++) {
        void *item = expected_item(context, i);
        size_t retries = 0;
        for (;;) {
            enum oq_status status = oq_try_push(context->queue, item);
            if (status == OQ_OK) {
                break;
            }
            CHECK(status == OQ_FULL);
            retries++;
            if (retries >= 64 || (next_random(&state) & 15u) == 0) {
                pt_thread_yield();
                retries = 0;
            }
        }
        if ((next_random(&state) & 127u) == 0) {
            pt_thread_yield();
        }
    }
}

static void consumer_thread(void *argument)
{
    struct stress_context *context = argument;
    uint32_t state = context->seed ^ UINT32_C(0x3c6ef372);
    if (state == 0) {
        state = 1;
    }

    for (size_t i = 0; i < context->operations; i++) {
        void *item = NULL;
        size_t retries = 0;
        for (;;) {
            enum oq_status status = oq_try_pop(context->queue, &item);
            if (status == OQ_OK) {
                break;
            }
            CHECK(status == OQ_EMPTY);
            retries++;
            if (retries >= 64 || (next_random(&state) & 15u) == 0) {
                pt_thread_yield();
                retries = 0;
            }
        }

        void *expected = expected_item(context, i);
        if (item != expected) {
            fprintf(stderr,
                    "stress test failed (seed 0x%08" PRIx32
                    ", operations %zu, capacity %zu, phase %s): FIFO mismatch "
                    "at index %zu (expected %p, got %p)\n",
                    active_seed, active_operations, active_capacity,
                    active_phase, i, expected, item);
            exit(EXIT_FAILURE);
        }
        if ((next_random(&state) & 127u) == 0) {
            pt_thread_yield();
        }
    }

    void *extra = (void *)&context->payloads[0];
    CHECK(oq_try_pop(context->queue, &extra) == OQ_EMPTY);
    CHECK(extra == (void *)&context->payloads[0]);
    CHECK(oq_size(context->queue) == 0);
}

static void run_phase(struct openqueue *queue, void **payloads, size_t operations,
                      uint32_t seed, size_t capacity, int null_pattern,
                      const char *phase)
{
    active_operations = operations;
    active_capacity = capacity;
    active_phase = phase;

    struct stress_context context;
    context.queue = queue;
    context.payloads = payloads;
    context.operations = operations;
    context.seed = seed;
    context.capacity = capacity;
    context.null_pattern = null_pattern;

    struct pt_thread *consumer = NULL;
    struct pt_thread *producer = NULL;
    if (pt_thread_start(&consumer, consumer_thread, &context) != 0) {
        fprintf(stderr,
                "stress test failed (seed 0x%08" PRIx32
                ", operations %zu, capacity %zu, phase %s): could not start "
                "consumer thread\n",
                active_seed, active_operations, active_capacity, active_phase);
        exit(EXIT_FAILURE);
    }
    if (pt_thread_start(&producer, producer_thread, &context) != 0) {
        fprintf(stderr,
                "stress test failed (seed 0x%08" PRIx32
                ", operations %zu, capacity %zu, phase %s): could not start "
                "producer thread\n",
                active_seed, active_operations, active_capacity, active_phase);
        exit(EXIT_FAILURE);
    }

    int producer_status = pt_thread_join(producer);
    int consumer_status = pt_thread_join(consumer);
    CHECK(producer_status == 0);
    CHECK(consumer_status == 0);

    CHECK(oq_size(queue) == 0);
    void *out = (void *)&payloads[0];
    CHECK(oq_try_pop(queue, &out) == OQ_EMPTY);
    CHECK(out == (void *)&payloads[0]);
}

static int parse_seed(const char *text, uint32_t *out_seed)
{
    char *end = NULL;
    unsigned long long value = strtoull(text, &end, 0);
    if (text[0] == '\0' || end == NULL || *end != '\0' || value == 0 ||
        value > UINT32_MAX) {
        return -1;
    }
    *out_seed = (uint32_t)value;
    return 0;
}

static int parse_operations(const char *text, size_t *out_operations)
{
    char *end = NULL;
    unsigned long long value = strtoull(text, &end, 0);
    if (text[0] == '\0' || end == NULL || *end != '\0' || value == 0 ||
        value > SIZE_MAX) {
        return -1;
    }
    size_t operations = (size_t)value;
    if (operations > SIZE_MAX / sizeof(void *)) {
        return -1;
    }
    *out_operations = operations;
    return 0;
}

int main(int argc, char **argv)
{
    uint32_t seed = UINT32_C(0x9e3779b9);
    size_t operations = STRESS_DEFAULT_OPERATIONS;

    if (argc > 3) {
        fprintf(stderr, "usage: %s [seed [operations]]\n", argv[0]);
        return 1;
    }
    if (argc >= 2 && parse_seed(argv[1], &seed) != 0) {
        fprintf(stderr, "invalid seed: %s\n", argv[1]);
        return 1;
    }
    if (argc >= 3 && parse_operations(argv[2], &operations) != 0) {
        fprintf(stderr, "invalid operation count: %s\n", argv[2]);
        return 1;
    }

    /* Failures report the seed given on the command line, so rerunning with
     * that seed and operation count reproduces them. */
    active_seed = seed;
    void **payloads = (void **)malloc(operations * sizeof(*payloads));
    if (payloads == NULL) {
        fprintf(stderr, "stress test failed: out of memory\n");
        return 1;
    }

    static const size_t capacities[] = { 2, 4, 64, 1024 };
    for (size_t i = 0; i < sizeof(capacities) / sizeof(capacities[0]); i++) {
        size_t capacity = capacities[i];
        struct openqueue *queue = NULL;
        if (oq_create(capacity, &queue) != OQ_OK) {
            fprintf(stderr,
                    "stress test failed (seed 0x%08" PRIx32
                    ", operations %zu, capacity %zu): queue creation failed\n",
                    seed, operations, capacity);
            free((void *)payloads);
            return 1;
        }
        CHECK(oq_capacity(queue) == capacity);

        run_phase(queue, payloads, operations, mix_seed(seed, capacity, 1),
                  capacity, 0, "pointer");
        size_t pattern_operations = operations / 4 + 1;
        run_phase(queue, payloads, pattern_operations,
                  mix_seed(seed, capacity, 2), capacity, 1, "null-pattern");
        oq_destroy(queue);
    }

    free((void *)payloads);
    printf("stress test passed (seed 0x%08" PRIx32 ", operations %zu)\n", seed,
           operations);
    return 0;
}
