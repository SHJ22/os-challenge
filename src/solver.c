#include "solver.h"
#ifndef OS_CHALLANGE_SOLVER_H
#define OS_CHALLANGE_SOLVER_H
#include <stdint.h>
/* TODO: Implementer beregningsdelen her med den udleverede SHA-256. */
#define SOLVER_HASH_LEN 32
int solver_find(const uint8_t hash[SOLVER_HASH_LEN],
                 uint64_t start,
                 uint64_t end,
                 uint64_t *out_answer);
 
#endif
