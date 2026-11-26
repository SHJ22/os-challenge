#ifndef OS_CHALLENGE_SOLVER_H
#define OS_CHALLENGE_SOLVER_H
#include "Hash.h"

#define SOLVER_HASH_LEN SHA256_DIGEST_LENGTH

/* Søg i intervallet [start, end) efter tallet, der giver den angivne hash. */
int solver_find(const uint8_t hash[SOLVER_HASH_LEN],
                 uint64_t start,
                 uint64_t end,
                 uint64_t *out_answer);
#endif
