#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "openqueue.h"
#include "platform_thread.h"

#define MAX_RUNS 100
#define BENCH_OPERATIONS 1000000UL

#define OPENQUEUE_STRINGIFY_IMPL(value) #value
#define OPENQUEUE_STRINGIFY(value) OPENQUEUE_STRINGIFY_IMPL(value)

struct bench_result {
    double seconds;
    unsigned long long operations;
    unsigned long long checksum;
};

struct benchmark {
    const char *name;
    struct bench_result (*run)(void);
};

struct mutex_queue {
    void **slots;
    size_t capacity;
    size_t mask;
    size_t head;
    size_t tail;
    struct pt_mutex *mutex;
};

struct bench_context {
    struct openqueue *queue;
    struct mutex_queue *mutex_queue;
    void **payloads;
    size_t operations;
    unsigned long long checksum;
};

static void fail(const char *message)
{
    fprintf(stderr, "benchmark failure: %s\n", message);
    exit(1);
}

static void *xmalloc(size_t size)
{
    void *ptr = malloc(size);
    if (ptr == NULL) {
        fail("out of memory");
    }
    return ptr;
}

static double now_seconds(void)
{
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) != TIME_UTC) {
        fail("timespec_get failed");
    }
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static struct mutex_queue *mutex_queue_create(size_t capacity)
{
    struct mutex_queue *queue = xmalloc(sizeof(*queue));
    queue->slots = (void **)xmalloc(capacity * sizeof(*queue->slots));
    queue->capacity = capacity;
    queue->mask = capacity - 1;
    queue->head = 0;
    queue->tail = 0;
    queue->mutex = pt_mutex_create();
    if (queue->mutex == NULL) {
        fail("mutex creation failed");
    }
    return queue;
}

static void mutex_queue_destroy(struct mutex_queue *queue)
{
    pt_mutex_destroy(queue->mutex);
    free((void *)queue->slots);
    free(queue);
}

static enum oq_status mutex_queue_try_push(struct mutex_queue *queue,
                                           void *item)
{
    if (pt_mutex_lock(queue->mutex) != 0) {
        fail("mutex lock failed");
    }
    enum oq_status status;
    if (queue->head - queue->tail == queue->capacity) {
        status = OQ_FULL;
    } else {
        queue->slots[queue->head & queue->mask] = item;
        queue->head++;
        status = OQ_OK;
    }
    if (pt_mutex_unlock(queue->mutex) != 0) {
        fail("mutex unlock failed");
    }
    return status;
}

static enum oq_status mutex_queue_try_pop(struct mutex_queue *queue,
                                          void **out_item)
{
    if (pt_mutex_lock(queue->mutex) != 0) {
        fail("mutex lock failed");
    }
    enum oq_status status;
    if (queue->head == queue->tail) {
        status = OQ_EMPTY;
    } else {
        *out_item = queue->slots[queue->tail & queue->mask];
        queue->tail++;
        status = OQ_OK;
    }
    if (pt_mutex_unlock(queue->mutex) != 0) {
        fail("mutex unlock failed");
    }
    return status;
}

static void spsc_producer(void *argument)
{
    struct bench_context *context = argument;
    for (size_t i = 0; i < context->operations; i++) {
        void *item = (void *)&context->payloads[i];
        size_t retries = 0;
        for (;;) {
            enum oq_status status = oq_try_push(context->queue, item);
            if (status == OQ_OK) {
                break;
            }
            if (status != OQ_FULL) {
                fail("unexpected push status");
            }
            retries++;
            if (retries >= 64) {
                pt_thread_yield();
                retries = 0;
            }
        }
    }
}

static void spsc_consumer(void *argument)
{
    struct bench_context *context = argument;
    for (size_t i = 0; i < context->operations; i++) {
        void *item = NULL;
        size_t retries = 0;
        for (;;) {
            enum oq_status status = oq_try_pop(context->queue, &item);
            if (status == OQ_OK) {
                break;
            }
            if (status != OQ_EMPTY) {
                fail("unexpected pop status");
            }
            retries++;
            if (retries >= 64) {
                pt_thread_yield();
                retries = 0;
            }
        }
        if (item != (void *)&context->payloads[i]) {
            fail("spsc queue returned an item out of order");
        }
    }
    context->checksum = context->operations;
}

static void mutex_producer(void *argument)
{
    struct bench_context *context = argument;
    for (size_t i = 0; i < context->operations; i++) {
        void *item = (void *)&context->payloads[i];
        size_t retries = 0;
        for (;;) {
            enum oq_status status =
                mutex_queue_try_push(context->mutex_queue, item);
            if (status == OQ_OK) {
                break;
            }
            if (status != OQ_FULL) {
                fail("unexpected baseline push status");
            }
            retries++;
            if (retries >= 64) {
                pt_thread_yield();
                retries = 0;
            }
        }
    }
}

static void mutex_consumer(void *argument)
{
    struct bench_context *context = argument;
    for (size_t i = 0; i < context->operations; i++) {
        void *item = NULL;
        size_t retries = 0;
        for (;;) {
            enum oq_status status =
                mutex_queue_try_pop(context->mutex_queue, &item);
            if (status == OQ_OK) {
                break;
            }
            if (status != OQ_EMPTY) {
                fail("unexpected baseline pop status");
            }
            retries++;
            if (retries >= 64) {
                pt_thread_yield();
                retries = 0;
            }
        }
        if (item != (void *)&context->payloads[i]) {
            fail("baseline queue returned an item out of order");
        }
    }
    context->checksum = context->operations;
}

static struct bench_result bench_spsc(size_t capacity)
{
    struct openqueue *queue = NULL;
    if (oq_create(capacity, &queue) != OQ_OK) {
        fail("queue creation failed");
    }
    if (oq_capacity(queue) != capacity) {
        fail("unexpected queue capacity");
    }
    void **payloads = (void **)xmalloc(BENCH_OPERATIONS * sizeof(*payloads));

    struct bench_context context;
    context.queue = queue;
    context.mutex_queue = NULL;
    context.payloads = payloads;
    context.operations = BENCH_OPERATIONS;
    context.checksum = 0;

    struct pt_thread *consumer = NULL;
    struct pt_thread *producer = NULL;
    double start = now_seconds();
    if (pt_thread_start(&consumer, spsc_consumer, &context) != 0) {
        fail("consumer thread creation failed");
    }
    if (pt_thread_start(&producer, spsc_producer, &context) != 0) {
        fail("producer thread creation failed");
    }
    int producer_status = pt_thread_join(producer);
    int consumer_status = pt_thread_join(consumer);
    if (producer_status != 0 || consumer_status != 0) {
        fail("thread join failed");
    }
    double elapsed = now_seconds() - start;

    unsigned long long checksum = context.checksum;
    oq_destroy(queue);
    free((void *)payloads);
    return (struct bench_result){ elapsed, BENCH_OPERATIONS, checksum };
}

static struct bench_result bench_mutex(size_t capacity)
{
    struct mutex_queue *queue = mutex_queue_create(capacity);
    void **payloads = (void **)xmalloc(BENCH_OPERATIONS * sizeof(*payloads));

    struct bench_context context;
    context.queue = NULL;
    context.mutex_queue = queue;
    context.payloads = payloads;
    context.operations = BENCH_OPERATIONS;
    context.checksum = 0;

    struct pt_thread *consumer = NULL;
    struct pt_thread *producer = NULL;
    double start = now_seconds();
    if (pt_thread_start(&consumer, mutex_consumer, &context) != 0) {
        fail("consumer thread creation failed");
    }
    if (pt_thread_start(&producer, mutex_producer, &context) != 0) {
        fail("producer thread creation failed");
    }
    int producer_status = pt_thread_join(producer);
    int consumer_status = pt_thread_join(consumer);
    if (producer_status != 0 || consumer_status != 0) {
        fail("thread join failed");
    }
    double elapsed = now_seconds() - start;

    unsigned long long checksum = context.checksum;
    mutex_queue_destroy(queue);
    free((void *)payloads);
    return (struct bench_result){ elapsed, BENCH_OPERATIONS, checksum };
}

static struct bench_result bench_spsc_64(void)
{
    return bench_spsc(64);
}

static struct bench_result bench_mutex_64(void)
{
    return bench_mutex(64);
}

static struct bench_result bench_spsc_65536(void)
{
    return bench_spsc(65536);
}

static struct bench_result bench_mutex_65536(void)
{
    return bench_mutex(65536);
}

static int compare_double(const void *left, const void *right)
{
    double a = *(const double *)left;
    double b = *(const double *)right;
    return (a > b) - (a < b);
}

static const char *compiler_description(void)
{
#if defined(__clang__)
    return "Clang " __clang_version__;
#elif defined(_MSC_VER)
    return "MSVC " OPENQUEUE_STRINGIFY(_MSC_VER);
#elif defined(__GNUC__)
    return "GCC " __VERSION__;
#else
    return "unknown";
#endif
}

static const char *optimization_status(void)
{
#if defined(__OPTIMIZE__)
    return "enabled";
#elif defined(__GNUC__) || defined(__clang__)
    return "disabled";
#else
    return "not reported";
#endif
}

int main(int argc, char **argv)
{
    int runs = 5;

    if (argc > 2) {
        fprintf(stderr, "usage: %s [runs]\n", argv[0]);
        return 1;
    }
    if (argc == 2) {
        char *end = NULL;
        long value = strtol(argv[1], &end, 10);
        if (argv[1][0] == '\0' || end == NULL || *end != '\0' || value < 1 ||
            value > MAX_RUNS) {
            fprintf(stderr, "invalid run count: %s\n", argv[1]);
            return 1;
        }
        runs = (int)value;
    }

    static const struct benchmark benchmarks[] = {
        { "spsc_capacity_64", bench_spsc_64 },
        { "mutex_capacity_64", bench_mutex_64 },
        { "spsc_capacity_65536", bench_spsc_65536 },
        { "mutex_capacity_65536", bench_mutex_65536 },
    };

    printf("compiler: %s\n", compiler_description());
    printf("optimization: %s\n", optimization_status());
    printf("runs: %d (median)\n", runs);
    printf("%-24s %12s %12s %12s %14s\n", "benchmark", "median_ms",
           "operations", "ns_per_op", "ops_per_sec");

    for (size_t b = 0; b < sizeof(benchmarks) / sizeof(benchmarks[0]); b++) {
        double times[MAX_RUNS];
        unsigned long long operations = 0;
        for (int run = 0; run < runs; run++) {
            struct bench_result result = benchmarks[b].run();
            times[run] = result.seconds;
            operations = result.operations;
        }
        qsort(times, (size_t)runs, sizeof(times[0]), compare_double);
        double median = times[runs / 2];
        double ns_per_op =
            operations == 0 ? 0.0 : median * 1e9 / (double)operations;
        double ops_per_sec = median == 0.0 ? 0.0 : (double)operations / median;
        printf("%-24s %12.3f %12llu %12.2f %14.0f\n", benchmarks[b].name,
               median * 1000.0, operations, ns_per_op, ops_per_sec);
    }

    return 0;
}
