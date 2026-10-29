# OS Challenge Server

Serveren behandler OS-challengens binære TCP-protokol. Hver forbindelse indeholder
én SHA-256-forespørgsel: 32 hashbytes, et 64-bit starttal, et 64-bit sluttal og
et prioritetsniveau. Serveren leder i intervallet `[start, end)` og sender det
fundne tal tilbage som 8 bytes. Talfelterne i netværkspakken er big-endian;
inputtet til SHA-256 er tallet kodet som 8 little-endian bytes.

## Kør lokalt

Byg og start serveren i én terminal:

```sh
make
./server 5003
```

Send en lokal testforespørgsel fra en anden terminal:

```sh
sh run-client.sh 5003
```

Klienten sender SHA-256-hashen for tallet `1` med søgeintervallet `[1, 2)`.
Serveren skal svare `1`.

## Kør i kursus-VM'erne

Start serveren i server-VM'en:

```sh
sh run-vm.sh server
```

Kør derefter kursusklienten i klient-VM'en i en anden terminal:

```sh
sh run-vm.sh client
```

Scriptene forventer, at `arm64`-mappen ligger ved siden af dette repository i
`os-challenge-common`, og at Vagrant-maskinerne hedder `server` og `client`.

## Kodefiler

- `src/main.c` validerer portargumentet.
- `src/server.c` modtager hele forespørgselspakker, køer opgaver efter prioritet
  og sender svarene tilbage.
- `src/solver.c` søger efter tallet i det angivne interval.
- `src/Hash.c` bruger den medfølgende SHA-256-implementering.
- `src/messages.h` indeholder størrelser og bytepositioner for protokollen.
- `provided/` indeholder den medfølgende SHA-256-header.
- `tests/` indeholder kontrakt-, solver-, CLI- og integrationstests.
- `Makefile` og `CMakeLists.txt` bygger serveren.

## Brancher

- `main` er repositoryets standardbranch.
- `Fred` er arbejdsbranchen for den serverversion, som denne README og
  testpakken beskriver.
- `seb-kode` indeholder tidligere arbejde med request-modtagelse og solver.

Opgaven forventer, at afleveringsløsningen findes på standardbranchen. Den
testede version ligger aktuelt i arbejdsgrenen på `Fred` og skal derfor
overføres til `main` før aflevering.

## Kør tests

```sh
make
python3 -m unittest discover -s tests -v
```

Testene kontrollerer pakkernes størrelser og feltoffsets, SHA-256-søgningens
byteorden og intervalgrænser samt portargumentet. Integrationstestene afprøver
TCP-protokollen, fragmenterede pakker, samtidige klienter og gentagne
forbindelser. De bliver markeret som sprunget, hvis miljøet forbyder TCP-bind;
de øvrige tests kører stadig.
