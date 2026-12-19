#ifndef PLATFORM_THREAD_H
#define PLATFORM_THREAD_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/*
 * Small thread and mutex adapter used only by tests and benchmarks.
 * It is not part of the installed openqueue library.
 */
struct pt_thread;
struct pt_mutex;
typedef void (*pt_thread_fn)(void *context);

/* Starts a thread and stores its handle. Returns 0 on success, -1 on failure.
 */
int pt_thread_start(struct pt_thread **out_thread, pt_thread_fn fn,
		    void *context);

/* Waits for a thread, releases its handle, and returns 0 on success. */
int pt_thread_join(struct pt_thread *thread);

/* Offers the processor to another runnable thread. */
void pt_thread_yield(void);

/* Creates or destroys a mutex. pt_mutex_create returns NULL on failure. */
struct pt_mutex *pt_mutex_create(void);
void pt_mutex_destroy(struct pt_mutex *mutex);

/* Returns 0 on success, nonzero on failure. */
int pt_mutex_lock(struct pt_mutex *mutex);
int pt_mutex_unlock(struct pt_mutex *mutex);

/* Returns a monotonic clock reading in seconds. Aborts if the clock cannot
 * be read. */
double pt_monotonic_seconds(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif
