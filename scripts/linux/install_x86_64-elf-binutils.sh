#!/usr/bin/env bash

set -Eeuo pipefail

TOOLCHAIN_PREFIX="${HYDRA_TOOLCHAIN_PREFIX:-$HOME/opt/cross}"
JOBS="${HYDRA_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || printf '2')}"
WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/hydra-binutils.XXXXXX")"
trap 'rm -rf -- "$WORK_DIR"' EXIT

fetch() {
    local url="$1" destination="$2"
    if command -v curl >/dev/null 2>&1; then
        curl -fL --retry 3 "$url" -o "$destination"
    elif command -v wget >/dev/null 2>&1; then
        wget -O "$destination" "$url"
    else
        printf 'error: install curl or wget to download binutils\n' >&2
        return 1
    fi
}

mkdir -p "$TOOLCHAIN_PREFIX" "$WORK_DIR/build"
cd "$WORK_DIR"
fetch "https://ftp.gnu.org/gnu/binutils/binutils-2.42.tar.xz" binutils.tar.xz
tar -xf binutils.tar.xz
cd "$WORK_DIR/build"

"$WORK_DIR/binutils-2.42/configure" \
    --target=x86_64-elf \
    --prefix="$TOOLCHAIN_PREFIX" \
    --with-sysroot \
    --disable-nls \
    --disable-werror
make -j "$JOBS"
make install

printf 'Installed x86_64-elf binutils under %s\n' "$TOOLCHAIN_PREFIX"
