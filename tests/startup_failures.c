/* Inject pthread_create failures without opening an internet socket. */
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>

static unsigned calls, fail_at;
static int fake_socket(int domain, int type, int protocol)
{
    (void)domain; (void)type; (void)protocol;
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return -1;
    close(pair[1]);
    return pair[0];
}
static int fake_bind(int fd, const struct sockaddr *address, socklen_t length)
{
    (void)fd; (void)address; (void)length;
    return 0;
}
static int fake_listen(int fd, int backlog)
{
    (void)fd; (void)backlog;
    return 0;
}
static int fake_create(pthread_t *thread, const pthread_attr_t *attributes,
                       void *(*worker)(void *), void *argument)
{
    (void)attributes; (void)worker; (void)argument;
    *thread = pthread_self();
    return ++calls == fail_at ? EAGAIN : 0;
}
static int fake_join(pthread_t thread, void **result)
{
    (void)thread; (void)result;
    return 0;
}
#define socket fake_socket
#define bind fake_bind
#define listen fake_listen
#define pthread_create fake_create
#define pthread_join fake_join
#include "../src/server.c"
#undef socket
#undef bind
#undef listen
#undef pthread_create
#undef pthread_join

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    fail_at = (unsigned)strtoul(argv[1], NULL, 10);
    int result = server_run(5003);
    if (result != 1 || calls != fail_at) return 1;
    puts("PASS startup: thread creation failure is reported immediately");
    return 0;
}
