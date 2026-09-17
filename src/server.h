#ifndef OS_CHALLENGE_SERVER_H
#define OS_CHALLENGE_SERVER_H

#include <stdint.h>

/* Starter en sekventiel TCP-server. Stop med Ctrl+C. */
int server_run(uint16_t port);

#endif
