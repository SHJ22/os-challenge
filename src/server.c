#include "server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "messages.h"
#include "solver.h"

#define LISTED_BACKLOG 1024
#define IO_THREADS 8
#define NUM_PRIORITIES 16

/* Prioritetskø: 16 niveauer, FIFO inden for hvert niveau */
typedef struct job {
    int fd;
    uint8_t hash[SOLVER_HASH_LEN];
    uint64_t start;
    uint64_t end;
    struct job *next;
} job_t;

typedef struct {
    job_t *head[NUM_PRIORITIES];
    job_t *tail[NUM_PRIORITIES];
    size_t pending;
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
} job_queue_t;

static job_queue_t g_queue;
static int g_listenfd;

static int queue_init(job_queue_t *q) {
    memset(q, 0, sizeof(*q));

    int rc = pthread_mutex_init(&q->lock, NULL);
    if (rc != 0) {
        return rc;
    }

    rc = pthread_cond_init(&q->not_empty, NULL);
    if (rc != 0) {
        pthread_mutex_destroy(&q->lock);
    }

    return rc;
}

/* p er mellem 1 og 16 på ledningen; vi mapper til 0..15 */
static int level_index(uint8_t p) {
    int level = (int)p - 1;
    if (level < 0) level = 0;
    if (level >= NUM_PRIORITIES) level = NUM_PRIORITIES - 1;
    return level;
}

static void queue_push(job_queue_t *q, job_t *j, uint8_t priority) {
    int level = level_index(priority);
    j->next = NULL;
    pthread_mutex_lock(&q->lock);
    if (q->tail[level]) {
        q->tail[level]->next = j;
        q->tail[level] = j;
    } else {
        q->head[level] = q->tail[level] = j;
    }
    q->pending++;
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->lock);
}

/* Højeste prioritet først, FIFO inden for samme niveau */
static job_t *queue_pop(job_queue_t *q) {
    pthread_mutex_lock(&q->lock);
    while (q->pending == 0) {
        pthread_cond_wait(&q->not_empty, &q->lock);
    }
    job_t *job = NULL;
    for (int level = NUM_PRIORITIES - 1; level >= 0; level--) {
        if (q->head[level]) {
            job = q->head[level];
            q->head[level] = job->next;
            if (!q->head[level]) q->tail[level] = NULL;
            break;
        }
    }
    q->pending--;
    pthread_mutex_unlock(&q->lock);
    return job;
}

/* Protokollfelterne er big-endian; hash-inputtet håndteres separat som little-endian. */
static uint64_t read_u64_be(const uint8_t bytes[8])
{
    uint64_t value = 0;
    for (size_t i = 0; i < 8; i++) {
        value = (value << 8) | bytes[i];
    }
    return value;
}

static void write_u64_be(uint8_t bytes[8], uint64_t value)
{
    for (size_t i = 8; i > 0; i--) {
        bytes[i - 1] = (uint8_t)(value & UINT64_C(0xff));
        value >>= 8;
    }
}

/* Hjælpefunktioner: læs/skriv præcis len bytes */
static int read_full(int fd, void *buf, size_t len)
{
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, (char *)buf + got, len - got, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1; /* modparten lukkede for tidligt */
        got += (size_t)n;
    }
    return 0;
}

static int write_full(int fd, const void *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, (const char *)buf + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

/* IO-tråd: accept, læs de 49 bytes, læg job i køen */
static void *io_worker(void *arg)
{
    (void)arg;
    for (;;) {
        int fd = accept(g_listenfd, NULL, NULL);
        if (fd < 0) {
            continue; /* forbigående fejl: bliv ved med at betjene */
        }

        uint8_t buf[PACKET_REQUEST_SIZE];
        if (read_full(fd, buf, PACKET_REQUEST_SIZE) != 0) {
            close(fd);
            continue;
        }

        job_t *job = malloc(sizeof(job_t));
        if (!job) {
            close(fd);
            continue;
        }

        memcpy(job->hash, buf + PACKET_REQUEST_HASH_OFFSET, SOLVER_HASH_LEN);

        job->start = read_u64_be(buf + PACKET_REQUEST_START_OFFSET);
        job->end = read_u64_be(buf + PACKET_REQUEST_END_OFFSET);
        job->fd = fd;

        uint8_t priority = buf[PACKET_REQUEST_PRIO_OFFSET];
        queue_push(&g_queue, job, priority);
    }
    return NULL;
}

/* Beregningstråd: tag job, find svaret, send det, luk forbindelsen */
static void *compute_worker(void *arg)
{
    (void)arg;
    for (;;) {
        job_t *job = queue_pop(&g_queue);

        uint64_t answer = 0;
        if (!solver_find(job->hash, job->start, job->end, &answer)) {
            /* Protokollen har intet felt til fejlstatus; luk i stedet for at sende et falsk svar. */
            close(job->fd);
            free(job);
            continue;
        }

        uint8_t resp[PACKET_RESPONSE_SIZE];
        write_u64_be(resp + PACKET_RESPONSE_ANSWER_OFFSET, answer);

        write_full(job->fd, resp, PACKET_RESPONSE_SIZE);
        close(job->fd);
        free(job);
    }
    return NULL;
}

int server_run(uint16_t port)
{
    /* En klient, der lukker forbindelsen, må ikke stoppe serveren. */
    signal(SIGPIPE, SIG_IGN);

    g_listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (g_listenfd < 0) {
        perror("socket");
        return 1;
    }

    int reuse = 1;
    if (setsockopt(g_listenfd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt");
        close(g_listenfd);
        return 1;
    }

    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_ANY); /* alle IP-adresser, jf. opgaven */

    if (bind(g_listenfd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("bind");
        close(g_listenfd);
        return 1;
    }

    if (listen(g_listenfd, LISTED_BACKLOG) < 0) {
        perror("listen");
        close(g_listenfd);
        return 1;
    }

    int rc = queue_init(&g_queue);
    if (rc != 0) {
        fprintf(stderr, "queue initialization failed: %s\n", strerror(rc));
        close(g_listenfd);
        return 1;
    }

    long n_compute = sysconf(_SC_NPROCESSORS_ONLN);
    if (n_compute < 1) n_compute = 1;

    pthread_t *compute_tids = malloc(sizeof(*compute_tids) * (size_t)n_compute);
    if (!compute_tids) {
        perror("malloc");
        close(g_listenfd);
        return 1;
    }

    for (long i = 0; i < n_compute; i++) {
        rc = pthread_create(&compute_tids[i], NULL, compute_worker, NULL);
        if (rc != 0) {
            fprintf(stderr, "pthread_create compute worker: %s\n", strerror(rc));
            close(g_listenfd);
            free(compute_tids);
            return 1;
        }
    }

    pthread_t io_tids[IO_THREADS];
    for (int i = 0; i < IO_THREADS; i++) {
        rc = pthread_create(&io_tids[i], NULL, io_worker, NULL);
        if (rc != 0) {
            fprintf(stderr, "pthread_create I/O worker: %s\n", strerror(rc));
            close(g_listenfd);
            free(compute_tids);
            return 1;
        }
    }

    printf("OS challenge server listening on port %u\n", (unsigned)port);
    fflush(stdout);

    for (int i = 0; i < IO_THREADS; i++) pthread_join(io_tids[i], NULL);
    for (long i = 0; i < n_compute; i++) pthread_join(compute_tids[i], NULL);

    free(compute_tids);
    return 0;
}
