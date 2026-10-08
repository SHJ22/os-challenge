#include "solver.h"


/* TODO: Implementer beregningsdelen her med den udleverede SHA-256. */
#define LONESHA256_IMPLEMENTATION
#include "lonesha256.h"
 
#include <string.h>
 
#if defined(__linux__)
  #include <endian.h>
#elif defined(__APPLE__)
  #include <libkern/OSByteOrder.h>
  #define htole64(x) OSSwapHostToLittleInt64(x)
#endif

int solver_find(const uint8_t hash[SOLVER_HASH_LEN], unit64_t start, unit64_t end, unit64_t *out_answer)
{
for (uint64_t n = start; n < end; n++) {
        /* Input til SHA-256 er n som 8 little-endian bytes. */
        uint64_t le = htole64(n);
        uint8_t candidate[8];
        memcpy(candidate, &le, sizeof(le));
 
        uint8_t digest[SOLVER_HASH_LEN];
        lonesha256(digest, candidate, sizeof(candidate));
 
        if (memcmp(digest, hash, SOLVER_HASH_LEN) == 0) {
            *out_answer = n;
            return 1;
        }
    }
    return 0;
}
