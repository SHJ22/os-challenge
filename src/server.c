#include "server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

int server_run(uint16_t port)
{
    /* En klient, der lukker forbindelsen, må ikke stoppe serveren. */
    signal(SIGPIPE, SIG_IGN);

    int server = socket(AF_INET, SOCK_STREAM, 0);
    if (server < 0) {
        perror("socket");
        return 1;
    }

    int reuse = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server, (struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(server, 5) < 0) {
        perror("bind/listen");
        close(server);
        return 1;
    }

    printf("Echo-server klar på 127.0.0.1:%u. Stop med Ctrl+C.\n", (unsigned)port);
    fflush(stdout);

    for (;;) {
        int client = accept(server, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            close(server);
            return 1;
        }

        /* Modtag bytes, og send de samme bytes tilbage. */
        char buffer[1024];
        for (;;) {
            ssize_t received = recv(client, buffer, sizeof(buffer), 0);
            if (received < 0 && errno == EINTR) continue;
            if (received <= 0) break;

            ssize_t sent = 0;
            while (sent < received) {
                ssize_t count = send(client, buffer + sent, (size_t)(received - sent), 0);
                if (count < 0 && errno == EINTR) continue;
                if (count <= 0) break;
                sent += count;
            }
            if (sent < received) break;
        }

        close(client);
    }
}
