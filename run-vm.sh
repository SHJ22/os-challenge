#!/bin/sh
set -eu
cd "$(dirname "$0")/../arm64"

case "${1:-server}" in
    server)
        exec vagrant ssh server -c 'cd /home/vagrant/os-challenge-common/OS-challenge && make && ./server'
        ;;
    client)
        exec vagrant ssh server -c 'cd /home/vagrant/os-challenge-common/OS-challenge && sh run-client.sh'
        ;;
    *)
        printf 'Brug: sh run-vm.sh server | client\n' >&2
        exit 1
        ;;
esac
