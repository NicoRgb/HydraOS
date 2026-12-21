#!/usr/bin/env bash

set -Eeuo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd -- "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${HYDRA_BUILD_DIR:-$REPO_DIR/build}"
if [[ "$BUILD_DIR" != /* ]]; then
    BUILD_DIR="$REPO_DIR/$BUILD_DIR"
fi
STAGE_DIR="$BUILD_DIR/root"
QEMU="${QEMU:-qemu-system-x86_64}"
BUILD=1
HEADLESS=0

usage() {
    cat <<'EOF'
Usage: scripts/run.sh [--headless] [--no-build]

  --headless  Hide the SDL window and open the QEMU monitor on this terminal.
              Kernel e9-port output is written to build/e9.log.
  --no-build  Boot the most recently built ISO and staged FAT disk.
EOF
}

while (($#)); do
    case "$1" in
        --headless) HEADLESS=1 ;;
        --no-build) BUILD=0 ;;
        -h|--help) usage; exit 0 ;;
        *) printf 'error: unknown option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

if ((BUILD)); then
    "$SCRIPT_DIR/build.sh"
fi

if ! command -v "$QEMU" >/dev/null 2>&1; then
    printf 'error: QEMU executable not found: %s\n' "$QEMU" >&2
    exit 1
fi
if [[ ! -f "$BUILD_DIR/hydraos.iso" || ! -f "$BUILD_DIR/hydraos-fat32.img" || ! -d "$STAGE_DIR" ]]; then
    printf 'error: build output is missing; run scripts/build.sh first\n' >&2
    exit 1
fi

mkdir -p "$BUILD_DIR/tmp"
export TMPDIR="$BUILD_DIR/tmp"
QEMU_ARGS=(
    -cdrom "$BUILD_DIR/hydraos.iso"
    -boot order=d
    -drive "file=$BUILD_DIR/hydraos-fat32.img,format=raw,if=ide"
    -device virtio-gpu-pci
    -netdev user,id=net0
    -device virtio-net-pci,netdev=net0
    -no-shutdown
    -no-reboot
    -cpu qemu64
    -d guest_errors
    -debugcon "file:$BUILD_DIR/e9.log"
)

if ((HEADLESS)); then
    QEMU_ARGS+=(-display none -monitor stdio -serial none)
else
    QEMU_ARGS+=(-display sdl -monitor none)
fi

exec "$QEMU" "${QEMU_ARGS[@]}"
