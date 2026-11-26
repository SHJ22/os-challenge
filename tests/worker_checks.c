/* Full real C worker path over connected streams, including under sanitizers. */
#include "stream_adapter.c"
#include <assert.h>

static void *client_thread(void *argument)
{
    unsigned number = *(unsigned *)argument;
    for (unsigned i = 0; i < 100; i++) {
        uint64_t secret = 100000u + number * 100u + i;
        uint8_t input[8], request[PACKET_REQUEST_SIZE], response[8];
        for (unsigned b = 0; b < 8; b++) input[b] = (uint8_t)(secret >> (8u * b));
        assert(sha256_digest(input, sizeof(input), request) == 0);
        uint64_t start = htobe64(secret - 100), end = htobe64(secret + 1);
        memcpy(request + 32, &start, 8);
        memcpy(request + 40, &end, 8);
        request[48] = 1 + number % 16;
        int pair[2];
        assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
        assert(adapter_submit(pair[0]) == 0);
        assert(write_full(pair[1], request, sizeof(request)) == 0);
        assert(read_full(pair[1], response, sizeof(response)) == 0);
        uint64_t answer;
        memcpy(&answer, response, sizeof(answer));
        assert(be64toh(answer) == secret);
        uint8_t extra;
        assert(recv(pair[1], &extra, 1, 0) == 0);
        close(pair[1]);
    }
    return NULL;
}

int main(void)
{
    assert(adapter_start(4) == 0);
    pthread_t clients[16];
    unsigned numbers[16];
    for (unsigned i = 0; i < 16; i++) {
        numbers[i] = i;
        assert(pthread_create(&clients[i], NULL, client_thread, &numbers[i]) == 0);
    }
    for (unsigned i = 0; i < 16; i++) assert(pthread_join(clients[i], NULL) == 0);
    puts("PASS workers: 1600 correct responses, 16 clients, 8 IO threads, 4 compute threads");
    return 0;
}
