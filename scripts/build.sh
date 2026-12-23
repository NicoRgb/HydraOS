#!/usr/bin/env bash

set -Eeuo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd -- "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${HYDRA_BUILD_DIR:-$REPO_DIR/build}"
if [[ "$BUILD_DIR" != /* ]]; then
    BUILD_DIR="$REPO_DIR/$BUILD_DIR"
fi
case "$BUILD_DIR" in
    /|"$REPO_DIR"|"$HOME")
        printf 'error: refusing unsafe build directory: %s\n' "$BUILD_DIR" >&2
        exit 2
        ;;
esac
STAGE_DIR="$BUILD_DIR/root"

# The cross compiler is commonly installed under $HOME/opt/cross by the
# optional user-local toolchain scripts. No system-wide install is needed.
if [[ -d "$HOME/opt/cross/bin" ]]; then
    PATH="$HOME/opt/cross/bin:$PATH"
    export PATH
fi

for tool in python3 make x86_64-elf-gcc x86_64-elf-ld nasm grub-file grub-mkrescue xorriso; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        printf 'error: required build tool not found: %s\n' "$tool" >&2
        printf 'hint: run bash scripts/setup.sh to check the build dependencies\n' >&2
        exit 1
    fi
done

mkdir -p "$BUILD_DIR"
rm -rf -- "$STAGE_DIR"
mkdir -p "$STAGE_DIR"/{boot/grub,bin,lib,mod,include,resources}

cp -a "$REPO_DIR/kernel/include/." "$STAGE_DIR/include/"

for module_dir in "$REPO_DIR"/modules/*; do
    [[ -d "$module_dir" ]] || continue
    module="$(basename -- "$module_dir")"
    printf '==> Building module %s\n' "$module"
    make -C "$module_dir" "build/${module}_module.a" "ROOT=$STAGE_DIR"
    cp "$module_dir/build/${module}_module.a" "$STAGE_DIR/mod/${module}_module.a"
done

printf '==> Building kernel\n'
make -C "$REPO_DIR/kernel" build/kernel.elf "ROOT=$STAGE_DIR"
cp "$REPO_DIR/kernel/build/kernel.elf" "$STAGE_DIR/boot/hydrakernel"

for lib_dir in "$REPO_DIR"/libs/*; do
    [[ -d "$lib_dir" ]] || continue
    lib="$(basename -- "$lib_dir")"
    printf '==> Building library %s\n' "$lib"
    make -C "$lib_dir" "build/${lib}.a"
    cp "$lib_dir/build/${lib}.a" "$STAGE_DIR/lib/${lib}.a"
    if [[ -d "$lib_dir/include" ]]; then
        cp -a "$lib_dir/include/." "$STAGE_DIR/include/"
    fi
done

for app_dir in "$REPO_DIR"/apps/*; do
    [[ -d "$app_dir" ]] || continue
    app="$(basename -- "$app_dir")"
    printf '==> Building app %s\n' "$app"
    if [[ "$app" == "cmdutils" ]]; then
        make -C "$app_dir" all "ROOT=$STAGE_DIR"
        cp "$app_dir/build/echo" "$STAGE_DIR/bin/echo"
        cp "$app_dir/build/ls" "$STAGE_DIR/bin/ls"
        continue
    fi
    make -C "$app_dir" "build/${app}" "ROOT=$STAGE_DIR"
    cp "$app_dir/build/${app}" "$STAGE_DIR/bin/${app}"
    if [[ -d "$app_dir/resources" ]]; then
        cp -a "$app_dir/resources/." "$STAGE_DIR/resources/"
    fi
done

cat > "$STAGE_DIR/boot/grub/grub.cfg" <<'EOF'
set timeout=0
set default=0

menuentry "HydraOS" {
    multiboot2 /boot/hydrakernel klog=4660:4369
    boot
}
EOF

python3 "$SCRIPT_DIR/make_fat32.py" "$STAGE_DIR" "$BUILD_DIR/hydraos-fat32.img"
ISO_PATH="$BUILD_DIR/hydraos.iso"
printf '==> Creating bootable ISO: %s\n' "$ISO_PATH"
grub-mkrescue -o "$ISO_PATH" "$STAGE_DIR"
printf 'Build complete. Run with: bash scripts/run.sh --no-build\n'
