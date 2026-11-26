/* Native C checks, also run under Address/UndefinedBehavior/ThreadSanitizer.
 * No internet sockets are needed: wire helpers use connected socket pairs. */
#ifndef REQUEST_TIMEOUT_MS
#define REQUEST_TIMEOUT_MS 100
#endif
#ifndef SERVER_SOURCE
#define SERVER_SOURCE "../src/server.c"
#endif
#include SERVER_SOURCE
#include <assert.h>
#include <stdatomic.h>

static void key_for(uint64_t value, uint8_t key[32])
{
    memset(key, 0, 32);
    memcpy(key, &value, sizeof(value));
    key[31] = 0xA7;
}

static void *cache_thread(void *argument)
{
    unsigned thread = *(unsigned *)argument;
    for (unsigned i = 0; i < 2000; i++) {
        uint64_t value = 1000000u + thread * 2000u + i;
        uint8_t key[32];
        key_for(value, key);
        cache_insert(key, value);
        cache_insert(key, value);
        uint64_t result = 0;
        assert(cache_lookup(key, &result) && result == value);
    }
    return NULL;
}

static void check_cache(void)
{
    cache_init();
    uint8_t key[32];
    uint64_t result = 123;
    key_for(0, key);
    assert(!cache_lookup(key, &result) && result == 123);
    cache_insert(key, 0);
    assert(cache_lookup(key, &result) && result == 0);
    cache_insert(key, UINT64_MAX);
    assert(cache_lookup(key, &result) && result == 0);
    key_for(UINT64_MAX, key);
    cache_insert(key, UINT64_MAX);
    assert(cache_lookup(key, &result) && result == UINT64_MAX);

    /* Equal first four bytes force a bucket collision on both endian orders. */
    for (unsigned i = 1; i <= 128; i++) {
        memset(key, 0xD3, sizeof(key));
        memcpy(key + 8, &i, sizeof(i));
        cache_insert(key, i);
    }
    for (unsigned i = 1; i <= 128; i++) {
        memset(key, 0xD3, sizeof(key));
        memcpy(key + 8, &i, sizeof(i));
        assert(cache_lookup(key, &result) && result == i);
    }
    pthread_t threads[8];
    unsigned numbers[8];
    for (unsigned i = 0; i < 8; i++) {
        numbers[i] = i;
        assert(pthread_create(&threads[i], NULL, cache_thread, &numbers[i]) == 0);
    }
    for (unsigned i = 0; i < 8; i++) assert(pthread_join(threads[i], NULL) == 0);

    unsigned admitted = 2 + 128 + 8 * 2000;
    for (uint64_t i = 2000000; i < 2200100; i++) {
        key_for(i, key);
        cache_insert(key, i);
        if (cache_lookup(key, &result)) {
            assert(result == i);
            admitted++;
        }
    }
    assert(admitted == 200000);
    key_for(0, key);
    assert(cache_lookup(key, &result) && result == 0);
    key_for(2200099, key);
    assert(!cache_lookup(key, &result));
    puts("PASS cache: collisions, duplicates, 8 threads, exact 200000-entry capacity, overflow");
}

static void destroy_queue(job_queue_t *queue)
{
    assert(queue->pending == 0);
    pthread_cond_destroy(&queue->not_empty);
    pthread_mutex_destroy(&queue->lock);
}

static job_queue_t concurrent_queue;
static job_t jobs[8000];

static void *queue_producer(void *argument)
{
    unsigned thread = *(unsigned *)argument;
    for (unsigned i = thread * 1000; i < (thread + 1) * 1000; i++) {
        jobs[i].priority = 1 + i % 16;
        jobs[i].start = i;
        jobs[i].enqueued_ms = now_ms();
        queue_insert(&concurrent_queue, &jobs[i], 0);
    }
    return NULL;
}

static void check_queue(void)
{
    job_queue_t queue;
    queue_init(&queue);
    uint64_t now = now_ms();
    job_t low = {.priority = 1, .enqueued_ms = now};
    job_t high = {.priority = 16, .enqueued_ms = now};
    job_t middle = {.priority = 7, .enqueued_ms = now};
    queue_insert(&queue, &low, 0);
    queue_insert(&queue, &high, 0);
    queue_insert(&queue, &middle, 0);
    assert(queue_pop(&queue) == &high);
    assert(queue_pop(&queue) == &middle);
    assert(queue_pop(&queue) == &low);

    low.priority = high.priority = middle.priority = 3;
    queue_insert(&queue, &low, 0);
    queue_insert(&queue, &high, 0);
    queue_insert(&queue, &middle, 1);
    assert(queue_pop(&queue) == &middle);
    assert(queue_pop(&queue) == &low);
    assert(queue_pop(&queue) == &high);

    low.priority = 1;
    low.enqueued_ms = now_ms() - 100000;
    high.priority = 16;
    high.enqueued_ms = now_ms();
    queue_insert(&queue, &low, 0);
    queue_insert(&queue, &high, 0);
    assert(queue_pop(&queue) == &low);
    assert(queue_pop(&queue) == &high);
    destroy_queue(&queue);

    queue_init(&concurrent_queue);
    pthread_t threads[8];
    unsigned numbers[8];
    unsigned char seen[8000] = {0};
    for (unsigned i = 0; i < 8; i++) {
        numbers[i] = i;
        assert(pthread_create(&threads[i], NULL, queue_producer, &numbers[i]) == 0);
    }
    for (unsigned i = 0; i < 8000; i++) {
        job_t *job = queue_pop(&concurrent_queue);
        assert(job->start < 8000 && !seen[job->start]);
        seen[job->start] = 1;
    }
    for (unsigned i = 0; i < 8; i++) assert(pthread_join(threads[i], NULL) == 0);
    destroy_queue(&concurrent_queue);
    puts("PASS queue: 16 priorities, FIFO, resume, aging, 8000 jobs from 8 producers");
}

typedef struct { int fd; unsigned delay_ms; } writer_t;

static void *fragment_writer(void *argument)
{
    writer_t *writer = argument;
    for (unsigned char i = 0; i < 49; i++) {
        if (send(writer->fd, &i, 1, 0) != 1) break;
        struct timespec delay = {.tv_nsec = writer->delay_ms * 1000000L};
        nanosleep(&delay, NULL);
    }
    return NULL;
}

static void check_io(void)
{
    signal(SIGPIPE, SIG_IGN);
    int pair[2];
    unsigned char packet[49];
    pthread_t thread;
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    writer_t writer = {.fd = pair[1], .delay_ms = 1};
    assert(pthread_create(&thread, NULL, fragment_writer, &writer) == 0);
    assert(read_full(pair[0], packet, sizeof(packet)) == 0);
    for (unsigned i = 0; i < 49; i++) assert(packet[i] == i);
    assert(pthread_join(thread, NULL) == 0);
    close(pair[0]); close(pair[1]);

    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    close(pair[1]);
    assert(read_full(pair[0], packet, sizeof(packet)) == -1);
    assert(write_full(pair[0], packet, 8) == -1);
    close(pair[0]);

    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    uint64_t before = now_ms();
    alarm(3); /* Old code blocks forever here, rather than completing the test. */
    assert(read_full(pair[0], packet, sizeof(packet)) == -1);
    alarm(0);
    assert(now_ms() - before >= REQUEST_TIMEOUT_MS - 10);
    assert(now_ms() - before < REQUEST_TIMEOUT_MS + 1000);
    close(pair[0]); close(pair[1]);

    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    writer.fd = pair[1]; writer.delay_ms = 10;
    assert(pthread_create(&thread, NULL, fragment_writer, &writer) == 0);
    assert(read_full(pair[0], packet, sizeof(packet)) == -1);
    close(pair[0]);
    assert(pthread_join(thread, NULL) == 0);
    close(pair[1]);
    puts("PASS IO: real stream fragmentation, EOF, broken pipe, idle deadline, trickle deadline");
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    if (strcmp(argv[1], "cache") == 0) check_cache();
    else if (strcmp(argv[1], "queue") == 0) check_queue();
    else if (strcmp(argv[1], "io") == 0) check_io();
    else return 2;
    return 0;
}
