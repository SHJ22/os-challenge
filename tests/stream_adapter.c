/* Exercise the real IO/compute workers using connected stream sockets.
 * Only accept() is replaced by a pipe delivering already connected descriptors;
 * this adapter does not test TCP bind/listen/accept or a second machine. */
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>

static int incoming[2];

static int adapter_accept(int listener, struct sockaddr *address, socklen_t *length)
{
    (void)listener;
    (void)address;
    (void)length;
    int fd;
    ssize_t count;
    do { count = read(incoming[0], &fd, sizeof(fd)); }
    while (count < 0 && errno == EINTR);
    return count == sizeof(fd) ? fd : -1;
}

#define accept adapter_accept
#include "../src/server.c"
#undef accept

int adapter_start(unsigned workers)
{
    signal(SIGPIPE, SIG_IGN);
    if (pipe(incoming) != 0 || queue_init(&g_queue) != 0) return -1;
    cache_init();
    for (unsigned i = 0; i < IO_THREADS + workers; i++) {
        pthread_t thread;
        if (pthread_create(&thread, NULL,
                           i < IO_THREADS ? io_worker : compute_worker, NULL) != 0)
            return -1;
        pthread_detach(thread);
    }
    return 0;
}

int adapter_submit(int fd)
{
    ssize_t count;
    do { count = write(incoming[1], &fd, sizeof(fd)); }
    while (count < 0 && errno == EINTR);
    return count == sizeof(fd) ? 0 : -1;
}
