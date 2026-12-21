#!/usr/bin/env bash

set -Eeuo pipefail

TOOLCHAIN_PREFIX="${HYDRA_TOOLCHAIN_PREFIX:-$HOME/opt/cross}"
JOBS="${HYDRA_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || printf '2')}"
WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/hydra-gcc.XXXXXX")"
trap 'rm -rf -- "$WORK_DIR"' EXIT

fetch() {
    local url="$1" destination="$2"
    if command -v curl >/dev/null 2>&1; then
        curl -fL --retry 3 "$url" -o "$destination"
    elif command -v wget >/dev/null 2>&1; then
        wget -O "$destination" "$url"
    else
        printf 'error: install curl or wget to download GCC\n' >&2
        return 1
    fi
}

mkdir -p "$TOOLCHAIN_PREFIX" "$WORK_DIR/build"
cd "$WORK_DIR"
fetch "https://ftp.gnu.org/gnu/gcc/gcc-14.1.0/gcc-14.1.0.tar.xz" gcc.tar.xz
tar -xf gcc.tar.xz
cd "$WORK_DIR/build"

"$WORK_DIR/gcc-14.1.0/configure" \
    --target=x86_64-elf \
    --prefix="$TOOLCHAIN_PREFIX" \
    --disable-nls \
    --enable-languages=c,c++ \
    --without-headers \
    --disable-multilib
make -j "$JOBS" all-gcc
make -j "$JOBS" all-target-libgcc
make install-gcc
make install-target-libgcc

printf 'Installed x86_64-elf GCC under %s\n' "$TOOLCHAIN_PREFIX"
