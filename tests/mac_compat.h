/* SPDX-License-Identifier: MPL-2.0 */
/* tests/inst_tsan_mac.sh only: what src/inst.c takes from Linux, for a native build on the Mac under ThreadSanitizer
 * (it cannot start in the build image). Force-included. A semaphore is a dispatch one (TSan knows their order too) */
#ifndef MAC_COMPAT_H
#define MAC_COMPAT_H
#define _DARWIN_C_SOURCE
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <semaphore.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
typedef struct { dispatch_semaphore_t s; } mc_sem_t;
static inline int mc_sem_init(mc_sem_t *s) { s->s = dispatch_semaphore_create(0); return s->s ? 0 : -1; }
static inline int mc_sem_post(mc_sem_t *s) { dispatch_semaphore_signal(s->s); return 0; }
static inline int mc_sem_wait(mc_sem_t *s) { return dispatch_semaphore_wait(s->s, DISPATCH_TIME_FOREVER) ? -1 : 0; }
static inline int mc_sem_destroy(mc_sem_t *s) { dispatch_release(s->s); return 0; }
#define sem_t mc_sem_t
#define sem_init(s, a, b) mc_sem_init(s)
#define sem_post mc_sem_post
#define sem_wait mc_sem_wait
#define sem_destroy mc_sem_destroy
static inline const char *mc_exe(void)
{
    static char p[1024];
    uint32_t n = sizeof p;
    return _NSGetExecutablePath(p, &n) ? "" : p;
}
static inline ssize_t mc_readlink(const char *p, char *b, size_t n)
{
    if (strcmp(p, "/proc/self/exe"))
        return readlink(p, b, n);
    strncpy(b, mc_exe(), n);
    return (ssize_t)strnlen(b, n);
}
#define readlink mc_readlink
static inline int mc_pipe2(int fd[2], int flags)
{
    (void)flags;
    return pipe(fd) || fcntl(fd[0], F_SETFD, FD_CLOEXEC) || fcntl(fd[1], F_SETFD, FD_CLOEXEC);
}
#define pipe2 mc_pipe2
static inline int mc_getrusage(int w, struct rusage *r)   /* (its maxrss is in bytes here) */
{
    const int k = getrusage(w, r);
    r->ru_maxrss /= 1024;
    return k;
}
#define getrusage mc_getrusage
/* TSan on the Mac does not see what memset, memcpy and memmove touch (a race of two memsets is not reported, with
 * -fno-builtin either; the same bytes written by a loop are): loops here, so it does */
__attribute__((noinline, no_builtin)) static void *mc_set(void *d, int c, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        ((unsigned char *)d)[i] = (unsigned char)c;
    return d;
}
__attribute__((noinline, no_builtin)) static void *mc_move(void *d, const void *s, size_t n)
{
    size_t i;
    if ((const char *)d <= (const char *)s)
        for (i = 0; i < n; i++)
            ((unsigned char *)d)[i] = ((const unsigned char *)s)[i];
    else
        for (i = n; i-- > 0;)
            ((unsigned char *)d)[i] = ((const unsigned char *)s)[i];
    return d;
}
#undef memset
#undef memcpy
#undef memmove
#define memset mc_set
#define memcpy mc_move
#define memmove mc_move
#endif
