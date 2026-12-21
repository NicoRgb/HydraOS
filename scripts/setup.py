#!/usr/bin/env python3
"""Check HydraOS build tools and optionally install host tools/toolchain."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys


SCRIPT_DIR = Path(__file__).resolve().parent
TOOLCHAIN_DIR = Path(os.environ.get("HYDRA_TOOLCHAIN_PREFIX", Path.home() / "opt/cross"))
HOST_TOOLS = ("make", "nasm", "grub-file", "grub-mkrescue", "xorriso")
CROSS_TOOLS = (
    "x86_64-elf-gcc",
    "x86_64-elf-ld",
    "x86_64-elf-ar",
    "x86_64-elf-objcopy",
)
LINUX_PACKAGES = (
    "build-essential",
    "nasm",
    "grub-common",
    "grub-pc-bin",
    "xorriso",
    "qemu-system-x86",
    "bison",
    "flex",
    "libgmp-dev",
    "libmpc-dev",
    "libmpfr-dev",
    "texinfo",
    "xz-utils",
    "curl",
)
MAC_PACKAGES = ("nasm", "grub", "xorriso", "qemu", "x86_64-elf-binutils", "x86_64-elf-gcc")


def find_tool(name: str) -> str | None:
    search_path = os.environ.get("PATH", "")
    local_bin = str(TOOLCHAIN_DIR / "bin")
    if local_bin not in search_path.split(os.pathsep):
        search_path = local_bin + os.pathsep + search_path
    return shutil.which(name, path=search_path)


def missing_tools() -> tuple[list[str], list[str]]:
    host_missing = [name for name in HOST_TOOLS if find_tool(name) is None]
    cross_missing = [name for name in CROSS_TOOLS if find_tool(name) is None]
    return host_missing, cross_missing


def check() -> bool:
    host_missing, cross_missing = missing_tools()
    print("HydraOS build dependency check")
    print(f"User-local cross-toolchain location: {TOOLCHAIN_DIR}")
    for group, missing in (("host tools", host_missing), ("cross tools", cross_missing)):
        if missing:
            print(f"  missing {group}: {', '.join(missing)}")
        else:
            print(f"  {group}: ready")
    if find_tool("qemu-system-x86_64") is None:
        print("  optional run tool missing: qemu-system-x86_64")
    if host_missing or cross_missing:
        print("\nTo install host packages explicitly:")
        print("  bash scripts/setup.sh --install-system")
        if platform.system() == "Linux":
            print("To build the cross compiler into ~/opt/cross without root:")
            print("  bash scripts/setup.sh --install-cross")
        return False
    print("\nAll required build tools are available.")
    return True


def install_system() -> bool:
    system = platform.system()
    if system == "Linux":
        if shutil.which("apt-get") is None:
            print("error: automatic host package installation currently supports apt-get only", file=sys.stderr)
            return False
        command = ["sudo", "apt-get", "install", "-y", *LINUX_PACKAGES]
    elif system == "Darwin":
        if shutil.which("brew") is None:
            print("error: install Homebrew first, then rerun this command", file=sys.stderr)
            return False
        command = ["brew", "install", *MAC_PACKAGES]
    else:
        print(f"error: unsupported host platform: {system}", file=sys.stderr)
        return False

    print("Installing host tools. This step may use the system package manager.")
    try:
        subprocess.run(command, check=True)
    except (OSError, subprocess.CalledProcessError) as error:
        print(f"error: host tool installation failed: {error}", file=sys.stderr)
        return False
    return True


def install_cross() -> bool:
    if platform.system() != "Linux":
        print("error: --install-cross currently supports Linux; macOS can install cross GCC with Homebrew", file=sys.stderr)
        return False

    for tool in ("make", "gcc", "g++", "tar"):
        if shutil.which(tool) is None:
            print(f"error: {tool} is required to build the user-local cross compiler", file=sys.stderr)
            print("hint: run bash scripts/setup.sh --install-system first", file=sys.stderr)
            return False

    env = os.environ.copy()
    env["HYDRA_TOOLCHAIN_PREFIX"] = str(TOOLCHAIN_DIR)
    for script in ("install_x86_64-elf-binutils.sh", "install_x86_64-elf-gcc.sh"):
        try:
            subprocess.run(["bash", str(SCRIPT_DIR / "linux" / script)], check=True, env=env)
        except (OSError, subprocess.CalledProcessError) as error:
            print(f"error: cross-toolchain install failed in {script}: {error}", file=sys.stderr)
            return False
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install-system", action="store_true", help="install host packages using apt or Homebrew")
    parser.add_argument("--install-cross", action="store_true", help="build x86_64-elf binutils and GCC into ~/opt/cross on Linux")
    parser.add_argument("--all", action="store_true", help="install host packages and the cross compiler")
    args = parser.parse_args()

    if args.all:
        args.install_system = True
        args.install_cross = True
    if args.install_system and not install_system():
        return 1
    if args.install_cross and not install_cross():
        return 1
    return 0 if check() else 1


if __name__ == "__main__":
    raise SystemExit(main())
