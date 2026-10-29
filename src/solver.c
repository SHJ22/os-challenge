#include "solver.h"

#include <string.h>

int solver_find(const uint8_t hash[SOLVER_HASH_LEN],
                uint64_t start,
                uint64_t end,
                uint64_t *out_answer)
{
    if (hash == NULL || out_answer == NULL || start >= end) {
        return 0;
    }

    for (uint64_t n = start; n < end; n++) {
        /* Klienten hasher tallet som otte little-endian bytes. */
        uint8_t candidate[sizeof(n)];
        for (size_t i = 0; i < sizeof(candidate); i++) {
            candidate[i] = (uint8_t)(n >> (8U * i));
        }

        uint8_t digest[SOLVER_HASH_LEN];
        if (sha256_digest(candidate, sizeof(candidate), digest) != 0) {
            return 0;
        }

        if (memcmp(digest, hash, SOLVER_HASH_LEN) == 0) {
            *out_answer = n;
            return 1;
        }
    }

    return 0;
}
