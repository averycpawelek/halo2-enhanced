/* port/macos/host/compat.h: gives the port's shared C files their Linux calls on the Mac and keeps heap blocks and
   thread stacks inside the game's address window. The Mac build puts this header in front of those files.
   compat.c has most of the calls. */
#ifndef PORT_MACOS_COMPAT_H
#define PORT_MACOS_COMPAT_H
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "window.h"

/* ---- names the Mac has for the same thing ---- */

#define st_mtim st_mtimespec
#define st_atim st_atimespec
#define st_ctim st_ctimespec
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP PTHREAD_RECURSIVE_MUTEX_INITIALIZER
#ifndef TIMER_ABSTIME
#define TIMER_ABSTIME 1
#endif
/* a thread's number. The Mac's call of that name is about users: it answers every thread with the same -1 */
#undef SYS_gettid
#define SYS_gettid SYS_thread_selfid

/* ---- the threads that every picture waits for (graphics_device.c; runtime/game_waits.c) ---- */

void port_mac_rank_game(void);
void port_mac_rank_clock(void);
/* display.c */
void port_mac_display_begin(void);
int port_mac_display_rate(void);
long port_mac_display_nudge(const struct timespec *next, long period);
/* shown.c */
int port_mac_show(void *layer, const void *pixels, unsigned width, unsigned height, unsigned pitch, int x, int y,
                  unsigned to_width, unsigned to_height);
int port_mac_show_reads(const void *pixels);
void port_mac_show_forget(const void *pixels);
int port_mac_yield(void);
#define sched_yield port_mac_yield

/* ---- Linux's calls ---- */

int port_mac_clock_nanosleep(clockid_t, int, const struct timespec *, struct timespec *);
int port_mac_getcpuclockid(pthread_t, clockid_t *);
int port_mac_cond_clockwait(pthread_cond_t *, pthread_mutex_t *, clockid_t, const struct timespec *);
int port_mac_mutex_clocklock(pthread_mutex_t *, clockid_t, const struct timespec *);
int port_mac_fallocate(int, int, long long, long long);
void *port_mac_dlopen(const char *, int);
#ifdef __APPLE__ /* test/on_linux_test.py builds with this header too */
#include "sockets.h"
/* Linux takes this as a bit of a socket's kind: a program started later does not get the socket */
#define SOCK_CLOEXEC PORT_MAC_SOCK_CLOEXEC
/* every socket made here, with the bit or without it: a write to a closed one does not end the program by a signal */
int port_mac_socket(int, int, int);
#define socket port_mac_socket
/* the header and the game's bytes are named inside a structure, where the compiler pass does not see them */
ssize_t port_mac_sendmsg(int, const struct msghdr *, int);
ssize_t port_mac_recvmsg(int, struct msghdr *, int);
#define sendmsg port_mac_sendmsg
#define recvmsg port_mac_recvmsg
/* macOS 26's SDK has no pipe2. The flags are set after the pipe is made, so a program started by another thread in
   between could inherit it */
static inline int port_mac_pipe2(int ends[2], int flags)
{
	int i;
	if (pipe(ends) != 0)
		return -1;
	for (i = 0; i < 2; i++)
		if (((flags & O_CLOEXEC) && fcntl(ends[i], F_SETFD, FD_CLOEXEC) != 0) ||
			((flags & O_NONBLOCK) && fcntl(ends[i], F_SETFL, O_NONBLOCK) != 0))
		{
			const int why = errno;
			close(ends[0]);
			close(ends[1]);
			errno = why;
			return -1;
		}
	return 0;
}
#define pipe2 port_mac_pipe2
#endif
#define clock_nanosleep port_mac_clock_nanosleep
#define pthread_getcpuclockid port_mac_getcpuclockid
#define pthread_cond_clockwait port_mac_cond_clockwait
#define pthread_mutex_clocklock port_mac_mutex_clocklock
#define fallocate port_mac_fallocate
#define dlopen port_mac_dlopen
/* glibc's call to hand freed memory back to the system does nothing here */
static inline int malloc_trim(size_t keep) { (void)keep; return 0; }

/* ---- threads and blocks inside the window ---- */

int port_mac_thread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int port_mac_thread_join(pthread_t, void **);
int port_mac_thread_detach(pthread_t);
void *port_mac_malloc(size_t);
void *port_mac_calloc(size_t, size_t);
void *port_mac_realloc(void *, size_t);
char *port_mac_strdup(const char *);
#define pthread_create port_mac_thread_create
#define pthread_join port_mac_thread_join
#define pthread_detach port_mac_thread_detach
/* by name alone, so that free handed on as a function is the window's too */
#define malloc port_mac_malloc
#define calloc port_mac_calloc
#define realloc port_mac_realloc
#define free window_free
#undef strdup
#define strdup port_mac_strdup
#endif
