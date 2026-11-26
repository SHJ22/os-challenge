#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "Cache.h"
#include "messages.h"
#include "solver.h"

#define LISTED_BACKLOG 1024
#define IO_THREADS 64
#define NUM_PRIORITIES 16

/* En klient må ikke optage en IO-tråd uendeligt med en ufuldstændig pakke. */
#ifndef REQUEST_TIMEOUT_MS
#define REQUEST_TIMEOUT_MS 5000
#endif

/* Antal kandidater pr. tur, før et uafsluttet job lægges tilbage i køen, så
 * et nyere job med højere prioritet kan komme først. Meget stor værdi = slå fra. */
#ifndef CHUNK_SIZE
#define CHUNK_SIZE 50000
#endif

_Static_assert(CHUNK_SIZE > 0, "CHUNK_SIZE must be positive");
_Static_assert(REQUEST_TIMEOUT_MS > 0, "REQUEST_TIMEOUT_MS must be positive");

/* Aldring: hvert AGING_MS millisekunders ventetid hæver et jobs effektive
 * prioritet med ét niveau, så prioritet-1-jobs ikke sulter. 0 = slå fra. */
#ifndef AGING_MS
#define AGING_MS 200
#endif
/* Divisor må aldrig være 0, også når aldring er slået fra. */
#define AGING_DIV ((AGING_MS) > 0 ? (AGING_MS) : 1)

/* Prioritetskø: 16 niveauer, FIFO inden for hvert niveau */
typedef struct job {
    int fd;
    uint8_t hash[SOLVER_HASH_LEN];
    uint64_t start;  /* oprindeligt interval [start, end) */
    uint64_t cursor; /* næste kandidat, der skal prøves */
    uint64_t end;
    uint8_t priority;
    uint64_t enqueued_ms; /* tidspunkt for første indsættelse (bruges til aldring) */
    struct job *next;
} job_t;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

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
    int error = pthread_mutex_init(&q->lock, NULL);
    if (error != 0) return error;
    error = pthread_cond_init(&q->not_empty, NULL);
    if (error != 0) pthread_mutex_destroy(&q->lock);
    return error;
}

/* p er mellem 1 og 16 på ledningen; vi mapper til 0..15 */
static int level_index(uint8_t p) {
    int level = (int)p - 1;
    if (level < 0) level = 0;
    if (level >= NUM_PRIORITIES) level = NUM_PRIORITIES - 1;
    return level;
}

/* front = 0: bagest i niveauet (nyt job). front = 1: forrest (job på pause). */
static void queue_insert(job_queue_t *q, job_t *j, int front) {
    int level = level_index(j->priority);
    pthread_mutex_lock(&q->lock);
    if (!q->head[level]) {
        j->next = NULL;
        q->head[level] = q->tail[level] = j;
    } else if (front) {
        j->next = q->head[level];
        q->head[level] = j;
    } else {
        j->next = NULL;
        q->tail[level]->next = j;
        q->tail[level] = j;
    }
    q->pending++;
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->lock);
}

/* Vælger niveauet med højeste effektive prioritet. Uden aldring er det det
 * højeste ikke-tomme niveau; med aldring lægges ventetiden fra niveauets
 * ældste job til. Ved lighed vinder det højeste niveau. */
static job_t *queue_pop(job_queue_t *q) {
    pthread_mutex_lock(&q->lock);
    while (q->pending == 0) {
        pthread_cond_wait(&q->not_empty, &q->lock);
    }
    int best = -1;
    uint64_t best_eff = 0;
    uint64_t now = AGING_MS ? now_ms() : 0;
    for (int level = 0; level < NUM_PRIORITIES; level++) {
        job_t *h = q->head[level];
        if (!h) continue;
        uint64_t eff = (uint64_t)level;
        if (AGING_MS && now > h->enqueued_ms) eff += (now - h->enqueued_ms) / AGING_DIV;
        if (best < 0 || eff >= best_eff) { best = level; best_eff = eff; }
    }
    job_t *job = q->head[best];
    q->head[best] = job->next;
    if (!q->head[best]) q->tail[best] = NULL;
    q->pending--;
    pthread_mutex_unlock(&q->lock);
    return job;
}

/* Hjælpefunktioner: læs/skriv præcis len bytes */
static int read_full(int fd, void *buf, size_t len)
{
    size_t got = 0;
    uint64_t deadline = now_ms() + REQUEST_TIMEOUT_MS;
    while (got < len) {
        uint64_t now = now_ms();
        if (now >= deadline) return -1;
        struct pollfd ready = {.fd = fd, .events = POLLIN};
        int available = poll(&ready, 1, (int)(deadline - now));
        if (available < 0 && errno == EINTR) continue;
        if (available <= 0) return -1;
        ssize_t n = recv(fd, (char *)buf + got, len - got, MSG_DONTWAIT);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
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

/* Skriver det 8 bytes lange svar og lukker forbindelsen. */
static void send_answer_and_close(int fd, uint64_t answer)
{
    uint64_t answer_be = htobe64(answer);
    uint8_t resp[PACKET_RESPONSE_SIZE];
    memcpy(resp + PACKET_RESPONSE_ANSWER_OFFSET, &answer_be, 8);
    write_full(fd, resp, PACKET_RESPONSE_SIZE);
    close(fd);
}

/* IO-tråd: accept, læs de 49 bytes, læg job i køen */
static void *io_worker(void *arg)
{
    (void)arg;
    for (;;) {
        int fd = accept(g_listenfd, NULL, NULL);
        if (fd < 0) {
            if (errno != EINTR && errno != ECONNABORTED) {
                /* Undgå at spinne, hvis fx grænsen for åbne filer er nået. */
                struct timespec pause = {.tv_nsec = 10000000};
                nanosleep(&pause, NULL);
            }
            continue; /* forbigående fejl: bliv ved med at betjene */
        }

        struct timeval send_timeout = {.tv_sec = 5};
        if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO,
                       &send_timeout, sizeof(send_timeout)) != 0) {
            close(fd);
            continue;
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

        uint64_t start_be, end_be;
        memcpy(&start_be, buf + PACKET_REQUEST_START_OFFSET, 8);
        memcpy(&end_be, buf + PACKET_REQUEST_END_OFFSET, 8);
        job->start = be64toh(start_be);
        job->cursor = job->start;
        job->end = be64toh(end_be);
        job->fd = fd;

        /* Hurtig vej: er hashen allerede løst, og ligger svaret i det ønskede
         * interval, svarer vi med det samme uden at lægge jobbet i køen. */
        uint64_t cached;
        if (cache_lookup(job->hash, &cached) && cached >= job->start && cached < job->end) {
            send_answer_and_close(fd, cached);
            free(job);
            continue;
        }

        job->priority = buf[PACKET_REQUEST_PRIO_OFFSET];
        job->enqueued_ms = now_ms();
        queue_insert(&g_queue, job, 0);
    }
    return NULL;
}

/* Beregningstråd: løs jobbet i bidder. Efter hver bid lægges et uafsluttet job
 * tilbage forrest i sit niveau, så et job med højere prioritet, der er
 * ankommet i mellemtiden, kommer først. */
static void *compute_worker(void *arg)
{
    (void)arg;
    for (;;) {
        job_t *job = queue_pop(&g_queue);

        uint64_t answer = 0;
        int found = 0;

        /* Et identisk job kan være blevet løst, mens dette ventede i køen. */
        if (cache_lookup(job->hash, &answer) && answer >= job->start && answer < job->end) {
            found = 1;
        } else if (job->cursor < job->end) {
            uint64_t chunk_end = job->end;
            if (job->end - job->cursor > CHUNK_SIZE)
                chunk_end = job->cursor + CHUNK_SIZE;
            found = solver_find(job->hash, job->cursor, chunk_end, &answer);
            job->cursor = chunk_end;
            if (found) cache_insert(job->hash, answer);
        }

        if (!found && job->cursor < job->end) {
            queue_insert(&g_queue, job, 1); /* ikke færdig: tilbage i køen */
            continue;
        }

        if (!found) answer = 0; /* hele intervallet prøvet uden match */
        send_answer_and_close(job->fd, answer);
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
    setsockopt(g_listenfd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_ANY); /* alle IP-adresser, jf. opgaven */

    if (bind(g_listenfd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(g_listenfd, LISTED_BACKLOG) < 0) {
        perror("bind/listen");
        close(g_listenfd);
        return 1;
    }

    int error = queue_init(&g_queue);
    if (error != 0) {
        fprintf(stderr, "queue_init: %s\n", strerror(error));
        close(g_listenfd);
        return 1;
    }
    cache_init();

    long n_compute = sysconf(_SC_NPROCESSORS_ONLN);
    if (n_compute < 1) n_compute = 1;

    pthread_t *compute_tids = malloc(sizeof(pthread_t) * (size_t)n_compute);
    if (!compute_tids) {
        perror("malloc");
        close(g_listenfd);
        return 1;
    }

    /* main afslutter processen ved opstartsfejl; join aldrig en tråd,
     * som pthread_create ikke har oprettet. */
    pthread_t io_tids[IO_THREADS];
    for (int i = 0; i < IO_THREADS; i++) {
        error = pthread_create(&io_tids[i], NULL, io_worker, NULL);
        if (error != 0) {
            fprintf(stderr, "pthread_create (IO): %s\n", strerror(error));
            close(g_listenfd);
            free(compute_tids);
            return 1;
        }
    }
    for (long i = 0; i < n_compute; i++) {
        error = pthread_create(&compute_tids[i], NULL, compute_worker, NULL);
        if (error != 0) {
            fprintf(stderr, "pthread_create (compute): %s\n", strerror(error));
            close(g_listenfd);
            free(compute_tids);
            return 1;
        }
    }

    for (int i = 0; i < IO_THREADS; i++) pthread_join(io_tids[i], NULL);
    for (long i = 0; i < n_compute; i++) pthread_join(compute_tids[i], NULL);

    free(compute_tids);
    return 0;
}
