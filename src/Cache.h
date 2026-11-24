#ifndef OS_CHALLENGE_CACHE_H
#define OS_CHALLENGE_CACHE_H

#include <stdint.h>

#define CACHE_HASH_LEN 32

/* Svar-cache: husker hvilke tal serveren selv har fundet for en given hash.*/

void cache_init(void);

/* Returnerer 1 og skriver svaret til *answer, hvis hashen er kendt. */
int cache_lookup(const uint8_t hash[CACHE_HASH_LEN], uint64_t *answer);

/* Gemmer et fundet svar. Ignoreres stille, hvis cachen er fuld. */
void cache_insert(const uint8_t hash[CACHE_HASH_LEN], uint64_t answer);

#endif
