#ifndef OS_CHALLENGE_HASH_H
#define OS_CHALLENGE_HASH_H

#include <stddef.h>
#include <stdint.h>

#ifndef SHA256_DIGEST_LENGTH
#define SHA256_DIGEST_LENGTH 32
#endif

/* Beregn SHA-256 af et vilkårligt bytefelt med den udleverede lonesha256. */
int sha256_digest(const uint8_t *data, size_t length,
                  uint8_t digest[SHA256_DIGEST_LENGTH]);

#endif
