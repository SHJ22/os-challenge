#ifndef OS_CHALLENGE_SERVER_H
#define OS_CHALLENGE_SERVER_H

#include <stdint.h>

/* Starter en TCP-server med IO-tråde, beregningstråde og prioritetskø.
 * Returnerer 1 ved opstartsfejl. Stop med Ctrl+C. */
int server_run(uint16_t port);

#endif
