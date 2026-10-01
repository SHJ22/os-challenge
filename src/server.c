/* Vores egen header med deklarationen af server_run(). */
#include "server.h"

/* Biblioteker til netværk, fejlhåndtering, taltyper og udskrift. */
#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/*
 * Requestens format, som beskrevet i provided/messages.h:
 *
 * Byte  0–31: SHA-256-hash (32 bytes)
 * Byte 32–39: Start på søgeintervallet (8 bytes)
 * Byte 40–47: Slut på søgeintervallet (8 bytes)
 * Byte    48: Prioritet (1 byte)
 *
 * I alt: 49 bytes.
 */
enum {
    REQUEST_SIZE = 49,
    HASH_SIZE = 32,
    START_OFFSET = 32,
    END_OFFSET = 40,
    PRIORITY_OFFSET = 48
};

/*
 * Når beskeden er modtaget, gemmer vi dens felter her.
 * Det gør det nemmere at bruge dem senere i solveren.
 *
 * Vi modtager ikke direkte i denne struktur, fordi C kan
 * indsætte ekstra plads (padding) mellem felterne.
 */
struct request {
    unsigned char hash[HASH_SIZE];
    uint64_t start;
    uint64_t end;
    uint8_t priority;
};

/*
 * TCP leverer bytes som en strøm.
 * Ét recv()-kald modtager derfor ikke nødvendigvis alle 49 bytes.
 *
 * Denne funktion læser videre, indtil vi har modtaget size bytes.
 *
 * Returværdi:
 *   1 = Hele beskeden er modtaget.
 *   0 = Klienten lukkede, før beskeden begyndte.
 *  -1 = Fejl eller klienten lukkede midt i beskeden.
 */
static int recv_exact(int client, void *buffer, size_t size)
{
    /* En bytepointer gør det muligt at flytte én byte ad gangen. */
    unsigned char *bytes = buffer;

    /* Antal bytes, vi allerede har modtaget. */
    size_t total = 0;

    while (total < size) {
        /*
         * Skriv efter de bytes, vi allerede har modtaget.
         * Bed kun om det antal bytes, der stadig mangler.
         *
         * recv() venter her, indtil data ankommer, forbindelsen
         * lukkes, eller en fejl opstår.
         */
        ssize_t received = recv(client, bytes + total, size - total, 0);

        /*
         * Et negativt resultat betyder fejl.
         * EINTR betyder, at et signal afbrød kaldet; så prøver vi igen.
         */
        if (received < 0) {
            if (errno == EINTR) continue;
            return -1;
        }

        /*
         * Nul betyder, at klienten har lukket sin senderetning.
         * Har vi allerede modtaget noget, er beskeden ufuldstændig.
         */
        if (received == 0) {
            if (total == 0) return 0;

            errno = ECONNRESET;
            return -1;
        }

        /* Registrer fremgangen, før vi eventuelt læser igen. */
        total += (size_t)received;
    }

    return 1;
}

/*
 * Samler otte bytes til ét 64-bit-tal.
 *
 * Her antages big-endian: den mest betydende byte kommer først.
 * Det skal bekræftes i opgavebeskrivelsen.
 *
 * For hver byte flyttes det hidtidige tal otte bit til venstre,
 * og den næste byte sættes ind på de nederste otte bit.
 */
static uint64_t read_be64(const unsigned char *bytes)
{
    uint64_t value = 0;

    for (int i = 0; i < 8; i++) {
        value = (value << 8) | bytes[i];
    }

    return value;
}

/*
 * Modtager én hel request og oversætter dens rå bytes
 * til felterne i vores struktur.
 */
static int receive_request(int client, struct request *request)
{
    unsigned char packet[REQUEST_SIZE];

    /* Aflæs først felterne, når alle 49 bytes er modtaget. */
    int status = recv_exact(client, packet, sizeof(packet));
    if (status != 1) return status;

    /*
     * Hashen er 32 rå bytes, ikke en tekststreng.
     * Derfor kopierer vi den med memcpy().
     */
    memcpy(request->hash, packet, sizeof(request->hash));

    /* Start og slut fylder otte bytes hver og oversættes til tal. */
    request->start = read_be64(packet + START_OFFSET);
    request->end = read_be64(packet + END_OFFSET);

    /* Prioriteten fylder én byte og kan aflæses direkte. */
    request->priority = packet[PRIORITY_OFFSET];

    return 1;
}

/* Starter serveren og behandler én klient ad gangen. */
int server_run(uint16_t port)
{
    /*
     * Hvis vi senere sender til en klient, der har lukket forbindelsen,
     * skal SIGPIPE ikke afslutte hele serverprogrammet.
     * Vi kan i stedet håndtere fejlen fra send().
     */
    signal(SIGPIPE, SIG_IGN);

    /*
     * Opret en IPv4-socket til TCP.
     * Resultatet er et heltal, som identificerer socketen.
     */
    int server = socket(AF_INET, SOCK_STREAM, 0);
    if (server < 0) {
        perror("socket");
        return 1;
    }

    /*
     * Gør det normalt muligt at genstarte serveren på samme port,
     * selv om gamle forbindelser stadig er under afvikling.
     */
    int reuse = 1;
    if (setsockopt(server, SOL_SOCKET, SO_REUSEADDR,
                   &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt");
        close(server);
        return 1;
    }

    /*
     * Angiv serverens adresse:
     * - IPv4
     * - Den port, main.c sender ind
     * - 127.0.0.1, så kun denne computer kan forbinde
     *
     * htons() og htonl() konverterer til netværkets byteorden.
     */
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    /* Knyt socketen til den valgte adresse og port. */
    if (bind(server, (struct sockaddr *)&address,
             sizeof(address)) < 0) {
        perror("bind");
        close(server);
        return 1;
    }

    /*
     * Gør socketen klar til at modtage forbindelser.
     * 5 angiver den ønskede køstørrelse for ventende forbindelser;
     * det er ikke antallet af klienter, vi behandler samtidigt.
     */
    if (listen(server, 5) < 0) {
        perror("listen");
        close(server);
        return 1;
    }

    /* Vis, at serveren er startet. Flush sikrer udskrift med det samme. */
    printf("Server klar på 127.0.0.1:%u. Stop med Ctrl+C.\n",
           (unsigned)port);
    fflush(stdout);

    /* Fortsæt med at tage imod klienter, indtil programmet stoppes. */
    for (;;) {
        /*
         * Vent på en klient.
         * accept() giver en NY socket til denne klient.
         * Den oprindelige server-socket bruges fortsat til at lytte.
         *
         * NULL betyder, at vi ikke beder om klientens adresse.
         */
        int client = accept(server, NULL, NULL);

        if (client < 0) {
            if (errno == EINTR) continue;

            perror("accept");
            close(server);
            return 1;
        }

        /* Modtag og aflæs én request fra klienten. */
        struct request request;
        int status = receive_request(client, &request);

        if (status == 1) {
            /*
             * Udskriv felterne, så vi kan kontrollere modtagelsen.
             * Hashens bytes vises som hex: to tegn pr. byte.
             */
            printf("Modtaget request:\n");

            printf("  Hash: ");
            for (size_t i = 0; i < sizeof(request.hash); i++) {
                printf("%02x", (unsigned)request.hash[i]);
            }
            printf("\n");

            /* PRIu64 giver det korrekte udskriftsformat for uint64_t. */
            printf("  Start: %" PRIu64 "\n", request.start);
            printf("  Slut: %" PRIu64 "\n", request.end);
            printf("  Prioritet: %u\n", (unsigned)request.priority);
            fflush(stdout);

            /*
             * Her skal vi senere:
             * 1. Kalde solveren med hash og søgeinterval.
             * 2. Sende resultatet tilbage som otte bytes.
             */
        } else if (status < 0) {
            /* Vis fejlen; serveren kan stadig tage imod næste klient. */
            perror("receive_request");
        }

        /*
         * Luk denne klientforbindelse.
         * Løkken går derefter tilbage til accept().
         * Serverens lyttende socket forbliver åben.
         */
        close(client);
    }
}