//
// Created by Sebastian Hee Jensen on 17/09/2026.
//
#include "cache.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define CACHE_BUCKETS     (1u << 14)  /* antal lister i hash-tabellen          */
#define CACHE_MAX_ENTRIES 200000u     /* øvre grænse for hukommelsesforbrug    */

typedef struct entry {
    uint8_t hash[CACHE_HASH_LEN];
    uint64_t answer;
    struct entry *next;
} entry_t;

static entry_t *g_buckets[CACHE_BUCKETS];
static unsigned g_entries;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

/* SHA-256 er ligefordelt, så de første bytes duer som indeks direkte. */
static unsigned bucket_of(const uint8_t hash[CACHE_HASH_LEN])
{
    uint32_t v;
    memcpy(&v, hash, sizeof(v));
    return v & (CACHE_BUCKETS - 1u);
}

void cache_init(void)
{
    /* Tabellen er statisk nulstillet; intet at gøre. Findes for et tydeligt API. */
}

int cache_lookup(const uint8_t hash[CACHE_HASH_LEN], uint64_t *answer)
{
    int found = 0;
    pthread_mutex_lock(&g_lock);
    for (entry_t *e = g_buckets[bucket_of(hash)]; e; e = e->next) {
        if (memcmp(e->hash, hash, CACHE_HASH_LEN) == 0) {
            *answer = e->answer;
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return found;
}

void cache_insert(const uint8_t hash[CACHE_HASH_LEN], uint64_t answer)
{
    pthread_mutex_lock(&g_lock);
    unsigned b = bucket_of(hash);
    for (entry_t *e = g_buckets[b]; e; e = e->next) {
        if (memcmp(e->hash, hash, CACHE_HASH_LEN) == 0) {
            pthread_mutex_unlock(&g_lock); /* findes allerede */
            return;
        }
    }
    if (g_entries < CACHE_MAX_ENTRIES) {
        entry_t *e = malloc(sizeof(*e));
        if (e) {
            memcpy(e->hash, hash, CACHE_HASH_LEN);
            e->answer = answer;
            e->next = g_buckets[b];
            g_buckets[b] = e;
            g_entries++;
        }
    }
    pthread_mutex_unlock(&g_lock);
}
