#!/usr/bin/env python3
"""Create the small rootless FAT32 disk image used by the QEMU run script."""

from __future__ import annotations

import argparse
import math
from pathlib import Path
import struct
import sys


SECTOR_SIZE = 512
PARTITION_START = 2048
PARTITION_SECTORS = 262144  # 128 MiB, large enough to be unambiguously FAT32.
RESERVED_SECTORS = 32
FAT_COUNT = 2
SECTORS_PER_CLUSTER = 1
EOC = 0x0FFFFFFF


def short_name_bytes(name: str) -> bytes:
    if name in (".", ".."):
        return name.ljust(11).encode("ascii")
    base, dot, extension = name.partition(".")
    base = base.upper()
    extension = extension.upper() if dot else ""
    if not base or len(base) > 8 or len(extension) > 3:
        raise ValueError(f"not a valid 8.3 short name: {name}")
    return base.ljust(8).encode("ascii") + extension.ljust(3).encode("ascii")


def short_checksum(short_name: bytes) -> int:
    value = 0
    for byte in short_name:
        value = (((value & 1) << 7) | (value >> 1)) + byte
        value &= 0xFF
    return value


def lfn_entries(long_name: str, short_name: bytes) -> list[bytes]:
    units = list(struct.unpack(f"<{len(long_name.encode('utf-16le')) // 2}H", long_name.encode("utf-16le")))
    if len(units) % 13:
        units.append(0)
    units.extend([0xFFFF] * ((13 - len(units) % 13) % 13))
    chunks = [units[index:index + 13] for index in range(0, len(units), 13)]
    checksum = short_checksum(short_name)
    entries = []
    for chunk_index in reversed(range(len(chunks))):
        chunk = chunks[chunk_index]
        entry = bytearray(32)
        entry[0] = chunk_index + 1
        if chunk_index == len(chunks) - 1:
            entry[0] |= 0x40
        entry[11] = 0x0F
        entry[12] = 0
        entry[13] = checksum
        struct.pack_into("<5H", entry, 1, *chunk[0:5])
        struct.pack_into("<6H", entry, 14, *chunk[5:11])
        struct.pack_into("<H", entry, 26, 0)
        struct.pack_into("<2H", entry, 28, *chunk[11:13])
        entries.append(bytes(entry))
    return entries


def directory_entry(short_name: bytes, cluster: int, size: int, directory: bool = False) -> bytes:
    entry = bytearray(32)
    entry[:11] = short_name
    entry[11] = 0x10 if directory else 0x20
    struct.pack_into("<H", entry, 20, (cluster >> 16) & 0xFFFF)
    struct.pack_into("<H", entry, 26, cluster & 0xFFFF)
    struct.pack_into("<I", entry, 28, size)
    return bytes(entry)


def named_entries(long_name: str, short_name: str, cluster: int, size: int, directory: bool = False) -> list[bytes]:
    short = short_name_bytes(short_name)
    result = []
    if long_name.lower() != short_name.lower():
        result.extend(lfn_entries(long_name, short))
    result.append(directory_entry(short, cluster, size, directory))
    return result


class Fat32Image:
    def __init__(self, path: Path) -> None:
        self.path = path
        self.fat_sectors = math.ceil(
            (PARTITION_SECTORS - RESERVED_SECTORS + 2) /
            (SECTOR_SIZE // 4 + FAT_COUNT)
        )
        self.data_sector = RESERVED_SECTORS + FAT_COUNT * self.fat_sectors
        self.cluster_count = PARTITION_SECTORS - self.data_sector
        if self.cluster_count < 65525:
            raise RuntimeError("configured volume is too small for FAT32")
        self.next_cluster = 3  # cluster 2 is the FAT32 root directory
        self.fat_links: dict[int, int] = {0: 0x0FFFFFF8, 1: EOC, 2: EOC}
        self.cluster_data: dict[int, bytes] = {}

    def allocate(self, data: bytes) -> int:
        cluster_total = max(1, math.ceil(len(data) / (SECTOR_SIZE * SECTORS_PER_CLUSTER)))
        clusters = list(range(self.next_cluster, self.next_cluster + cluster_total))
        if clusters[-1] >= self.cluster_count + 2:
            raise RuntimeError("FAT32 image is out of free clusters")
        self.next_cluster = clusters[-1] + 1
        for index, cluster in enumerate(clusters):
            self.fat_links[cluster] = clusters[index + 1] if index + 1 < len(clusters) else EOC
            start = index * SECTOR_SIZE * SECTORS_PER_CLUSTER
            end = start + SECTOR_SIZE * SECTORS_PER_CLUSTER
            self.cluster_data[cluster] = data[start:end]
        return clusters[0]

    def write_cluster(self, image, cluster: int, data: bytes) -> None:
        cluster_size = SECTOR_SIZE * SECTORS_PER_CLUSTER
        offset = (PARTITION_START + self.data_sector + (cluster - 2) * SECTORS_PER_CLUSTER) * SECTOR_SIZE
        image.seek(offset)
        image.write(data[:cluster_size].ljust(cluster_size, b"\0"))

    def make_boot_sector(self) -> bytes:
        sector = bytearray(SECTOR_SIZE)
        sector[:3] = b"\xEB\x58\x90"
        sector[3:11] = b"HYDRAOS "
        struct.pack_into("<H", sector, 11, SECTOR_SIZE)
        sector[13] = SECTORS_PER_CLUSTER
        struct.pack_into("<H", sector, 14, RESERVED_SECTORS)
        sector[16] = FAT_COUNT
        sector[21] = 0xF8
        struct.pack_into("<H", sector, 24, 32)
        struct.pack_into("<H", sector, 26, 8)
        struct.pack_into("<I", sector, 28, PARTITION_START)
        struct.pack_into("<I", sector, 32, PARTITION_SECTORS)
        struct.pack_into("<I", sector, 36, self.fat_sectors)
        struct.pack_into("<I", sector, 44, 2)
        struct.pack_into("<H", sector, 48, 1)
        struct.pack_into("<H", sector, 50, 6)
        sector[64] = 0x80
        sector[66] = 0x29
        struct.pack_into("<I", sector, 67, 0x48594452)
        sector[71:82] = b"HYDRAOS    "
        sector[82:90] = b"FAT32   "
        sector[510:512] = b"\x55\xAA"
        return bytes(sector)

    @staticmethod
    def make_fsinfo(free_clusters: int, next_free: int) -> bytes:
        sector = bytearray(SECTOR_SIZE)
        struct.pack_into("<I", sector, 0, 0x41615252)
        struct.pack_into("<I", sector, 484, 0x61417272)
        struct.pack_into("<I", sector, 488, free_clusters)
        struct.pack_into("<I", sector, 492, next_free)
        struct.pack_into("<I", sector, 508, 0xAA550000)
        return bytes(sector)

    def write(self, files: list[tuple[str, str, Path]]) -> None:
        bin_cluster = self.allocate(b"")
        resource_cluster = self.allocate(b"")
        file_records: list[tuple[str, str, int, int, bool]] = []
        for parent, visible_name, source in files:
            data = source.read_bytes()
            cluster = self.allocate(data)
            file_records.append((parent, visible_name, cluster, len(data), False))

        bin_entries: list[bytes] = [
            directory_entry(short_name_bytes("."), bin_cluster, 0, True),
            directory_entry(short_name_bytes(".."), 0, 0, True),
        ]
        resource_entries: list[bytes] = [
            directory_entry(short_name_bytes("."), resource_cluster, 0, True),
            directory_entry(short_name_bytes(".."), 0, 0, True),
        ]
        for parent, visible_name, cluster, size, is_directory in file_records:
            alias = "ZAP32.PSF" if visible_name.lower() == "zap-light32.psf" else visible_name
            dest = bin_entries if parent == "bin" else resource_entries
            dest.extend(named_entries(visible_name, alias, cluster, size, is_directory))

        bin_data = b"".join(bin_entries)
        resources_data = b"".join(resource_entries)
        volume_label = bytearray(32)
        volume_label[:11] = b"HYDRAOS    "
        volume_label[11] = 0x08
        root_entries = [bytes(volume_label)]
        root_entries.extend(named_entries("bin", "BIN", bin_cluster, 0, True))
        root_entries.extend(named_entries("resources", "RESOUR~1", resource_cluster, 0, True))
        root_data = b"".join(root_entries)
        self.cluster_data[bin_cluster] = bin_data
        self.cluster_data[resource_cluster] = resources_data
        self.cluster_data[2] = root_data

        self.path.parent.mkdir(parents=True, exist_ok=True)
        image_bytes = (PARTITION_START + PARTITION_SECTORS) * SECTOR_SIZE
        with self.path.open("wb") as image:
            image.truncate(image_bytes)
            mbr = bytearray(SECTOR_SIZE)
            partition = bytearray(16)
            partition[0] = 0x00
            partition[1:4] = b"\x00\x02\x00"
            partition[4] = 0x0C
            partition[5:8] = b"\xFE\xFF\xFF"
            struct.pack_into("<I", partition, 8, PARTITION_START)
            struct.pack_into("<I", partition, 12, PARTITION_SECTORS)
            mbr[446:462] = partition
            mbr[510:512] = b"\x55\xAA"
            image.seek(0)
            image.write(mbr)

            boot = self.make_boot_sector()
            volume_offset = PARTITION_START * SECTOR_SIZE
            image.seek(volume_offset)
            image.write(boot)
            image.seek(volume_offset + SECTOR_SIZE)
            free_clusters = self.cluster_count - (self.next_cluster - 2)
            image.write(self.make_fsinfo(free_clusters, self.next_cluster))
            image.seek(volume_offset + 6 * SECTOR_SIZE)
            image.write(boot)
            image.seek(volume_offset + 7 * SECTOR_SIZE)
            image.write(self.make_fsinfo(free_clusters, self.next_cluster))

            fat_size = self.fat_sectors * SECTOR_SIZE
            fat = bytearray(fat_size)
            for cluster, link in self.fat_links.items():
                struct.pack_into("<I", fat, cluster * 4, link)
            fat_offset = volume_offset + RESERVED_SECTORS * SECTOR_SIZE
            for fat_index in range(FAT_COUNT):
                image.seek(fat_offset + fat_index * fat_size)
                image.write(fat)

            for cluster, data in self.cluster_data.items():
                self.write_cluster(image, cluster, data)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path, help="staged root filesystem from build.sh")
    parser.add_argument("image", type=Path, help="output disk image path")
    args = parser.parse_args()

    required = [
        ("bin", "sysinit", args.stage / "bin/sysinit"),
        ("bin", "shell", args.stage / "bin/shell"),
        ("bin", "terminal", args.stage / "bin/terminal"),
        ("bin", "echo", args.stage / "bin/echo"),
        ("bin", "ls", args.stage / "bin/ls"),
        ("resources", "logo.png", args.stage / "resources/logo.png"),
        ("resources", "zap-light32.psf", args.stage / "resources/zap-light32.psf"),
    ]
    missing = [str(path) for _, _, path in required if not path.is_file()]
    if missing:
        print("error: staged files are missing: " + ", ".join(missing), file=sys.stderr)
        return 1

    Fat32Image(args.image).write(required)
    print(f"Created FAT32 test disk: {args.image}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
