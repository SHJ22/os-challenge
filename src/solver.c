#include  <stdio.h>
#include <string.h>
#include "solver.h"
#include "lonesha256.h"
#include "messages.h"

int bruteforce(const unsigned char targetHash[SOLVER_HASH_LEN],
               uint64_t start,
               uint64_t end,
               uint64_t *answer)
{
    for (uint64_t candidate = start; candidate < end; candidate++) {
        unsigned char candidateHash[SOLVER_HASH_LEN];
        uint64_t input = htole64(candidate);

        lonesha256(
            candidateHash,
            (const unsigned char *)&input,
            sizeof(input)
        );

        if (memcmp(candidateHash, targetHash, SOLVER_HASH_LEN) == 0) {
            *answer = candidate;
            return 1;
        }
    }

    return 0;
}