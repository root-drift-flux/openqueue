/* NOLINTBEGIN(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp) */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
/* POSIX tells applications to define this to select POSIX headers. */
#define _POSIX_C_SOURCE 200809L
#endif
/* NOLINTEND(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp) */

#include <stdlib.h>

#include "platform_thread.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <process.h>
#include <stdint.h>
#include <windows.h>

struct pt_thread {
	HANDLE handle;
	pt_thread_fn fn;
	void *context;
};

struct pt_mutex {
	CRITICAL_SECTION section;
};

static unsigned __stdcall thread_entry(void *argument)
{
	struct pt_thread *thread = argument;
	thread->fn(thread->context);
	return 0;
}

int pt_thread_start(struct pt_thread **out_thread, pt_thread_fn fn,
		    void *context)
{
	if (out_thread == NULL)
		return -1;
	*out_thread = NULL;
	if (fn == NULL)
		return -1;

	struct pt_thread *thread = malloc(sizeof(*thread));
	if (thread == NULL)
		return -1;
	thread->fn = fn;
	thread->context = context;
	thread->handle =
		(HANDLE)_beginthreadex(NULL, 0, thread_entry, thread, 0, NULL);
	if (thread->handle == NULL) {
		free(thread);
		return -1;
	}
	*out_thread = thread;
	return 0;
}

int pt_thread_join(struct pt_thread *thread)
{
	if (thread == NULL)
		return -1;

	if (WaitForSingleObject(thread->handle, INFINITE) != WAIT_OBJECT_0) {
		/* The thread may still be running, so keep the handle and
		 * struct. */
		return -1;
	}
	/* The thread has ended, so close and free even if CloseHandle fails. */
	int result = CloseHandle(thread->handle) ? 0 : -1;
	free(thread);
	return result;
}

void pt_thread_yield(void)
{
	(void)SwitchToThread();
}

double pt_monotonic_seconds(void)
{
	LARGE_INTEGER counter;
	LARGE_INTEGER frequency;

	if (!QueryPerformanceCounter(&counter) ||
	    !QueryPerformanceFrequency(&frequency))
		abort();
	return (double)counter.QuadPart / (double)frequency.QuadPart;
}

struct pt_mutex *pt_mutex_create(void)
{
	struct pt_mutex *mutex = malloc(sizeof(*mutex));
	if (mutex == NULL)
		return NULL;
	InitializeCriticalSection(&mutex->section);
	return mutex;
}

void pt_mutex_destroy(struct pt_mutex *mutex)
{
	if (mutex == NULL)
		return;
	DeleteCriticalSection(&mutex->section);
	free(mutex);
}

int pt_mutex_lock(struct pt_mutex *mutex)
{
	if (mutex == NULL)
		return -1;
	EnterCriticalSection(&mutex->section);
	return 0;
}

int pt_mutex_unlock(struct pt_mutex *mutex)
{
	if (mutex == NULL)
		return -1;
	LeaveCriticalSection(&mutex->section);
	return 0;
}

#else

#include <pthread.h>
#include <sched.h>
#include <time.h>

struct pt_thread {
	pthread_t handle;
	pt_thread_fn fn;
	void *context;
};

struct pt_mutex {
	pthread_mutex_t mutex;
};

static void *thread_entry(void *argument)
{
	struct pt_thread *thread = argument;
	thread->fn(thread->context);
	return NULL;
}

int pt_thread_start(struct pt_thread **out_thread, pt_thread_fn fn,
		    void *context)
{
	if (out_thread == NULL)
		return -1;
	*out_thread = NULL;
	if (fn == NULL)
		return -1;

	struct pt_thread *thread = malloc(sizeof(*thread));
	if (thread == NULL)
		return -1;
	thread->fn = fn;
	thread->context = context;
	if (pthread_create(&thread->handle, NULL, thread_entry, thread) != 0) {
		free(thread);
		return -1;
	}
	*out_thread = thread;
	return 0;
}

int pt_thread_join(struct pt_thread *thread)
{
	if (thread == NULL)
		return -1;

	/* Only free once the thread has ended; on failure it may still run. */
	if (pthread_join(thread->handle, NULL) != 0)
		return -1;
	free(thread);
	return 0;
}

void pt_thread_yield(void)
{
	(void)sched_yield();
}

double pt_monotonic_seconds(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		abort();
	return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

struct pt_mutex *pt_mutex_create(void)
{
	struct pt_mutex *mutex = malloc(sizeof(*mutex));
	if (mutex == NULL)
		return NULL;
	if (pthread_mutex_init(&mutex->mutex, NULL) != 0) {
		free(mutex);
		return NULL;
	}
	return mutex;
}

void pt_mutex_destroy(struct pt_mutex *mutex)
{
	if (mutex == NULL)
		return;
	(void)pthread_mutex_destroy(&mutex->mutex);
	free(mutex);
}

int pt_mutex_lock(struct pt_mutex *mutex)
{
	if (mutex == NULL)
		return -1;
	return pthread_mutex_lock(&mutex->mutex) == 0 ? 0 : -1;
}

int pt_mutex_unlock(struct pt_mutex *mutex)
{
	if (mutex == NULL)
		return -1;
	return pthread_mutex_unlock(&mutex->mutex) == 0 ? 0 : -1;
}

#endif /* _WIN32 */
