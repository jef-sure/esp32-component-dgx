/*
 * host_heap.c
 *
 *  malloc() and its kin of a program built by ESP-IDF for its linux target,
 *  whole: a task is not switched off in the middle of one.
 *
 *  FreeRTOS switches the tasks there from SIGALRM, wherever the running one
 *  happens to be. One switched off inside the heap of the C library holds a
 *  lock of it, and a task of a higher priority that wants the same lock waits
 *  for ever: to FreeRTOS it is running, and the holder never goes on. The idle
 *  task is such a holder when it frees the stack of a deleted task.
 *
 *  So the signals are held back for the time of a call, and that has to be so
 *  for every call of the process: a task that waits for the lock with the
 *  signals held back stops the ticks too, and the holder would then not go on
 *  even at the same priority. The --wrap of the linker reaches the objects of
 *  the program only, not the calls the C library makes by itself, as in
 *  strdup() and fopen(), nor those of SDL. The functions defined here, in the
 *  program, take the place of those of the C library for all of them, and
 *  __real_malloc() of host_screen.c is the malloc() of this file.
 *
 *  A build with the address sanitizer keeps the functions of the sanitizer,
 *  whose heap has locks of its own, and its tasks can still stop so.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>

#if defined(ESP_PLATFORM) && defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__)
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>

/* the heap of glibc under the names it keeps for a program that defines malloc() */
void *__libc_malloc(size_t size);
void *__libc_calloc(size_t n, size_t size);
void *__libc_realloc(void *p, size_t size);
void *__libc_memalign(size_t align, size_t size);
void  __libc_free(void *p);

static sigset_t hold(void)
{
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    return old;
}

/* as the signals were: held back still, when the caller had them so */
static void let_go(sigset_t old)
{
    pthread_sigmask(SIG_SETMASK, &old, NULL);
}

void *malloc(size_t size)
{
    const sigset_t old = hold();
    void          *p   = __libc_malloc(size);
    let_go(old);
    return p;
}

void *calloc(size_t n, size_t size)
{
    const sigset_t old = hold();
    void          *p   = __libc_calloc(n, size);
    let_go(old);
    return p;
}

void *realloc(void *p, size_t size)
{
    const sigset_t old = hold();
    void          *q   = __libc_realloc(p, size);
    let_go(old);
    return q;
}

void free(void *p)
{
    if (!p) return;
    const sigset_t old = hold();
    __libc_free(p);
    let_go(old);
}

void *memalign(size_t align, size_t size)
{
    const sigset_t old = hold();
    void          *p   = __libc_memalign(align, size);
    let_go(old);
    return p;
}

void *aligned_alloc(size_t align, size_t size)
{
    if (!align || (align & (align - 1))) {
        errno = EINVAL;
        return NULL;
    }
    return memalign(align, size);
}

int posix_memalign(void **to, size_t align, size_t size)
{
    if (!align || (align & (align - 1)) || align % sizeof(void *)) return EINVAL;
    const int was = errno;
    void     *p   = memalign(align, size);
    errno         = was;
    if (!p) return ENOMEM;
    *to = p;
    return 0;
}
#endif
