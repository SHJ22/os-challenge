#define LONESHA256_IMPLEMENTATION
#include "lonesha256.h"

#include "Hash.h"

int sha256_digest(const uint8_t *data,
                  size_t length,
                  uint8_t digest[SHA256_DIGEST_LENGTH])
{
    static const uint8_t empty_input = 0;

    if (digest == NULL || (data == NULL && length != 0)) {
        return -1;
    }

    if (data == NULL) {
        data = &empty_input;
    }

    return lonesha256(digest, data, length);
}
