# HydraOS

HydraOS is a small hobby operating system for x86_64 written in C.

## Building

The build needs Bash, Python 3.9+, make, NASM, GRUB tools (`grub-file` and
`grub-mkrescue`), xorriso, and the `x86_64-elf` GCC/binutils toolchain. QEMU is
needed to run the OS. Python uses only its standard library; no virtualenv or
pip packages are required.

Check which tools are available:

```bash
bash scripts/setup.sh
```

On Linux, the optional user-local cross compiler can be built under
`~/opt/cross` without root access. It requires the host compiler and the
development packages listed by the setup helper:

```bash
bash scripts/setup.sh --install-cross
```

Host packages can be installed explicitly with `--install-system`. On Linux
that uses `sudo apt-get install`; on macOS it uses Homebrew. The default setup
command only checks dependencies and never changes the system.

Build the kernel, modules, libraries, apps, staged root filesystem, a FAT32
disk image, and a bootable ISO:

```bash
bash scripts/build.sh
```

Outputs are written under `build/`. The build does not mount filesystems, use
loop devices, or overwrite a disk image in the repository root. The small FAT32
disk used by QEMU is generated as a regular file, without root access.

Run with the SDL window:

```bash
bash scripts/run.sh
```

Run headless with the QEMU monitor on the terminal and kernel e9-port output
logged to `build/e9.log`:

```bash
bash scripts/run.sh --headless
```

Use `--no-build` to launch the existing build outputs. Set `HYDRA_BUILD_DIR`
to place build output elsewhere, and set `QEMU` to select a different QEMU
executable.

## Debugging

To use GDB to debug the kernel, run the provided command file:

```bash
gdb -x debug.gdb
```

## Screenshots

In the future there will be screenshots of the OS here.

## Contributing and Coding Style

Please follow the coding style of the project and use Conventional Commits.

## Authors

- Nico Grundei (<ni.grundei@gmail.com>)

## License

HydraOS is licensed under the GNU General Public License v3.0. See the
`LICENSE` file for details.
