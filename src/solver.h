#ifndef OS_CHALLENGE_SOLVER_H
#define OS_CHALLENGE_SOLVER_H
#define SOLVER_HASH_LEN 32

#include <stdint.h>

/* TODO: Aftal og deklarer beregningsdelens fælles funktioner og typer her. */
int solver_find(const uint8_t hash[SOLVER_HASH_LEN],
                 uint64_t start,
                 uint64_t end,
                 uint64_t *out_answer);
#endif
