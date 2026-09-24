#include "server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include "solver.h"
#include <pthread.h>

#include "lonesha256.h"
#include "messages.h"

#define LISTED_BACKLOG 1024
#define IO_THREADS 8
#define NUM_PRIORITIES 16


//priotetske 16 niveauer, FIFO indefor hvert niveau
typedef struct job {
    int fd;
    uint8_t hash[SOLVER_HASH_LEN];
    uint64_t start;
    uint64_t end;
    struct job *next;
} job_t;

typedef struct{
    job_t *head[NUM_PRIORITIES];
    job_t *tail[NUM_PRIORITIES];
    size_t pending;
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
} job_queue_t;

static job_queue_t g_queue;
static int g_listenfd;

static void queue_init(job_queue_t *q) {
    memset(q, 0, sizeof(*q));
    pthread_mutex_init(&q->lock, NULL);
    pthread_cond_init(&q->not_empty, NULL);
}

// p er mellem 1-16 i prioteten
static int level_index(uint8_t p) {
    int level = (int)p -1;
    if (level<0)level = 0;
    if (level>=NUM_PRIORITIES)level = NUM_PRIORITIES - 1;
    return level;
}
static void queue_push(job_queue_t *q, job_t *j, uint8_t priority) {
    int level = level_index(priority);
    j->next = NULL;
    pthread_mutex_lock(&q->lock);
    if (q->tail[level]) {
        q->tail[level]->next = j;
        q->tail[level] = j;
    }
    else {
        q->head[level] = q->tail[level] = j;
    }
    q->pending++;
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->lock);
}

// højeste prioritet
static job_t *queue_pop(job_queue_t *q) {
    pthread_mutex_lock(&q->lock);
    while (q->pending == 0) {
        pthread_cond_wait(&q->not_empty, &q->lock);
    }
    job_t *job = NULL;
    for (int level = NUM_PRIORITIES - 1; level >= 0; level--) {
        if (q->head[level]) {
            job = q->head[level];
            q->head[level] = job -> next;
            if (!q->head[level]) q->tail[level] = NULL;
            break;
        }
    }
    q->pending--;
    pthread_mutex_unlock(&q->lock);
    return job;
}

int server_run(uint16_t port)
{
    /* En klient, der lukker forbindelsen, må ikke stoppe serveren. */
    signal(SIGPIPE, SIG_IGN);

    int server = socket(AF_INET, SOCK_STREAM, 0);
    if (server < 0) {
        perror("socket");
        return 1;
    }

    int reuse = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server, (struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(server, 5) < 0) {
        perror("bind/listen");
        close(server);
        return 1;
    }

    printf("Echo-server klar på 127.0.0.1:%u. Stop med Ctrl+C.\n", (unsigned)port);
    fflush(stdout);

    for (;;) {
        int client = accept(server, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            close(server);
            return 1;
        }

        /* Modtag bytes, og send de samme bytes tilbage. */
        char buffer[1024];
        for (;;) {
            ssize_t received = recv(client, buffer, sizeof(buffer), 0);
            if (received < 0 && errno == EINTR) continue;
            if (received <= 0) break;

            /* Bufferen er bytes og har ikke nødvendigvis et afsluttende nul. */
            fputs("Klient: ", stdout);
            fwrite(buffer, 1, (size_t)received, stdout);
            if (buffer[received - 1] != '\n') putchar('\n');
            fflush(stdout);

            ssize_t sent = 0;
            while (sent < received) {
                ssize_t count = send(client, buffer + sent, (size_t)(received - sent), 0);
                if (count < 0 && errno == EINTR) continue;
                if (count <= 0) break;
                sent += count;
            }
            if (sent < received) break;
        }

        close(client);
    }
}
