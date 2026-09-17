# Enkel echo-server

En lille TCP-server skrevet i C. Klienten sender tekst, og serveren sender
præcis de samme bytes tilbage. Der er ingen hashing eller kryptering.

## Kør i VM fra CLion

Åbn denne delte projektmappe i CLion. Server-VM'en skal være startet.
Åbn to terminalfaner i projektmappen på din Mac.

Server, i den første terminal:

```sh
sh run-vm.sh server
```

Klient, i den anden terminal:

```sh
sh run-vm.sh client
```

Begge kommandoer forbinder til den samme Linux-VM. Den første bygger programmet
med GCC inde i VM'en og starter det. Den anden starter tekstklienten derinde.
Skriv en besked og tryk Enter. Stop programmerne med Ctrl+C.

CLions almindelige Run-knap bruger den lokale Mac-opsætning. Brug kommandoerne
ovenfor, når programmet skal køre i VM'en.

## Kør på din Mac

Åbn to terminalfaner i denne projektmappe, eksempelvis i CLions Terminal.

I den første:

```sh
make
./server
```

I den anden:

```sh
sh run-client.sh
```

Skriv eksempelvis `Hej server` og tryk Enter. Beskeden vises igen, fordi serveren
sender den tilbage. Klienten bruger programmet `nc`, som følger med macOS.
På Linux kræver klienten, at netcat er installeret.

Stop med **Ctrl+C** i hver terminal. Serveren behandler én klient ad gangen;
afslut den første klient, før den næste skal betjenes.

## Filer

- `src/main.c` starter serveren på port 5003.
- `src/server.c` åbner forbindelsen, modtager bytes og sender dem tilbage.
- `src/server.h` deklarerer funktionen, som starter serveren.
- `run-client.sh` starter tekstklienten.
- `CMakeLists.txt` er byggeopsætningen til CLion.
- `Makefile` er byggeopsætningen til terminalen.

De tidligere oprettede `solver`-filer og udleverede filer i `provided/` er gemt
til senere arbejde. De indgår ikke i echo-serveren.

## CLion

Åbn projektmappen som et **CMake project**, og vælg målet **server**, når CMake
er indlæst. Programmet kræver ingen argumenter. Klienten køres i en terminal.

Serveren lytter på `127.0.0.1:5003`, så klient og server kører på samme computer.
Dette er en selvstændig kommunikationsøvelse. OS-challenges udleverede klient
bruger et andet beskedformat og skal ikke bruges til denne echo-test.

## GitLab

Projektet er koblet til https://gitlab.gbar.dtu.dk/s255905/os-challenge.
Del kildefiler, byggeopsætning, scripts og README. `.gitignore` holder
byggefiler og personlige CLion-indstillinger ude af Git.

For at bruge VM-scriptet skal repositoryet hedde `OS-challenge` lokalt og
ligge direkte i den udleverede `os-challenge-common`-mappe ved siden af `arm64`.
VM-opsætningen følger med kursusmaterialet og er ikke en del af dette repository.
