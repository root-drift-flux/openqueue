#ifndef PLATFORM_THREAD_H
#define PLATFORM_THREAD_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Small thread and mutex adapter used only by tests and benchmarks.
 * It is not part of the installed openqueue library.
 */
typedef struct pt_thread pt_thread;
typedef struct pt_mutex pt_mutex;
typedef void (*pt_thread_fn)(void *context);

/* Starts a thread and stores its handle. Returns 0 on success, -1 on failure.
 */
int pt_thread_start(pt_thread **out_thread, pt_thread_fn fn, void *context);

/* Waits for a thread, releases its handle, and returns 0 on success. */
int pt_thread_join(pt_thread *thread);

/* Offers the processor to another runnable thread. */
void pt_thread_yield(void);

/* Creates or destroys a mutex. pt_mutex_create returns NULL on failure. */
pt_mutex *pt_mutex_create(void);
void pt_mutex_destroy(pt_mutex *mutex);

/* Returns 0 on success, nonzero on failure. */
int pt_mutex_lock(pt_mutex *mutex);
int pt_mutex_unlock(pt_mutex *mutex);

#ifdef __cplusplus
}
#endif

#endif
