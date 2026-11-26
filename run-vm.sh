#!/bin/sh
set -eu

repo_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
common_dir=${OS_CHALLENGE_COMMON:-$(dirname "$repo_dir")}
case "$(uname -m)" in
    arm64|aarch64) vm_arch=arm64 ;;
    *) vm_arch=x86_64 ;;
esac
if [ ! -f "$common_dir/$vm_arch/Vagrantfile" ]; then
    printf 'Sæt OS_CHALLENGE_COMMON til mappen os-challenge-common.\n' >&2
    exit 1
fi
cd "$common_dir/$vm_arch"

case "${1:-server}" in
    server)
        # Overfør den aktuelle kode, så vi ikke kommer til at teste en gammel
        # kopi i den delte VM-mappe. Byggefiler fra macOS overføres ikke.
        (cd "$repo_dir" && tar --no-xattrs --exclude=tests/artifacts --exclude=__pycache__ -cf - \
            src provided tests Makefile CMakeLists.txt README.md run-client.sh) | \
            vagrant ssh server --no-tty -c 'set -eu; build_dir=$(mktemp -d /tmp/os-challenge.XXXXXX); tar -xf - -C "$build_dir"; cd "$build_dir"; make; exec ./server 5003'
        ;;
    client|client-milestone|client-final)
        case "$1" in
            client) client_script=run-client.sh ;;
            client-milestone) client_script=run-client-milestone.sh ;;
            client-final) client_script=run-client-final.sh ;;
        esac
        exec vagrant ssh client -c "cd /home/vagrant/os-challenge-common && sh $client_script"
        ;;
    *)
        printf 'Brug: sh run-vm.sh server | client | client-milestone | client-final\n' >&2
        exit 1
        ;;
esac
