#ifndef LIBSYS_THREAD_H
#define LIBSYS_THREAD_H

/*
 * thread.h — one background thread and a recursive lock, for the sound mixer.
 *
 *   pthread   every system that has it
 *   PSP       its own threads: a pthread there has the main thread's priority
 *             and would wait until that one sleeps
 *   Win32     the Windows 95/98 build (Open Watcom has no pthread)
 *   none      DKE_NO_THREADS (browser, MS-DOS): the lock is empty and
 *             thread_start fails; the platform calls sfx_thread_step() from its
 *             event poll and delay instead
 */

#if defined(DKE_NO_THREADS)

typedef int thread_lock_t;
#define THREAD_LOCK_INIT 0
static inline void thread_lock(thread_lock_t *l)   { (void)l; }
static inline void thread_unlock(thread_lock_t *l) { (void)l; }
static inline int  thread_start(void (*fn)(void))  { (void)fn; return 0; }
static inline void thread_sleep_ms(int ms)         { (void)ms; }

#elif defined(__WATCOMC__)

#include <process.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct { CRITICAL_SECTION cs; volatile LONG ready; } thread_lock_t;
#define THREAD_LOCK_INIT { { 0 }, 0 }
/* First taken by the main thread, before the mixer thread exists. */
static void thread_lock(thread_lock_t *l) {
    if (!l->ready) { InitializeCriticalSection(&l->cs); l->ready = 1; }
    EnterCriticalSection(&l->cs);
}
static void thread_unlock(thread_lock_t *l) { LeaveCriticalSection(&l->cs); }
static void thread_entry(void *fn) { ((void (*)(void))fn)(); }
static int  thread_start(void (*fn)(void)) {
    return _beginthread(thread_entry, 65536, (void *)fn) != (unsigned long)-1;
}
static void thread_sleep_ms(int ms) { Sleep((DWORD)ms); }

#elif defined(__PSP__)

/* psptypes.h has a u32 of its own, a long: keep it apart from common.h's. */
#define u32 psp_u32
#include <pspkernel.h>
#undef u32

typedef struct { SceLwMutexWorkarea m; volatile int ready; } thread_lock_t;
#define THREAD_LOCK_INIT { { 0 }, 0 }
/* First taken by the main thread, before the mixer thread exists. */
static inline void thread_lock(thread_lock_t *l) {
    if (!l->ready) { sceKernelCreateLwMutex(&l->m, "dke lock", PSP_LW_MUTEX_ATTR_RECURSIVE, 0, NULL); l->ready = 1; }
    sceKernelLockLwMutex(&l->m, 1, NULL);
}
static inline void thread_unlock(thread_lock_t *l) { sceKernelUnlockLwMutex(&l->m, 1); }
static int thread_entry(SceSize n, void *fn) { (void)n; (*(void (**)(void))fn)(); return 0; }
static inline int thread_start(void (*fn)(void)) {
    SceUID t = sceKernelCreateThread("dke mixer", thread_entry, 0x18, 0x10000, THREAD_ATTR_USER | THREAD_ATTR_VFPU, NULL);
    return t >= 0 && sceKernelStartThread(t, sizeof(fn), &fn) >= 0;
}
static inline void thread_sleep_ms(int ms) { sceKernelDelayThread((SceUInt)ms * 1000); }

#else

#include <pthread.h>
#include <unistd.h>

typedef struct { pthread_mutex_t m; int ready; } thread_lock_t;
#define THREAD_LOCK_INIT { PTHREAD_MUTEX_INITIALIZER, 0 }
/* First taken by the main thread, before the mixer thread exists. */
static inline void thread_lock(thread_lock_t *l) {
    if (!l->ready) {
        pthread_mutexattr_t a;
        pthread_mutexattr_init(&a);
        pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&l->m, &a);
        pthread_mutexattr_destroy(&a);
        l->ready = 1;
    }
    pthread_mutex_lock(&l->m);
}
static inline void thread_unlock(thread_lock_t *l) { pthread_mutex_unlock(&l->m); }
static void *thread_entry(void *fn) { ((void (*)(void))fn)(); return NULL; }
static inline int thread_start(void (*fn)(void)) {
    pthread_t t;
    if (pthread_create(&t, NULL, thread_entry, (void *)fn) != 0) return 0;
    pthread_detach(t);
    return 1;
}
static inline void thread_sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }

#endif

#endif /* LIBSYS_THREAD_H */
