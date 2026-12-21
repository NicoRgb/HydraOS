#include <fat32.h>
#include <kernel/kmm.h>
#include <kernel/string.h>

/*
 known bugs / unsupported features:
 - no deleting directories
 - clusters are not deleted from directories when their are no needed anymore
 - long filenames can't go over multiple clusters
 - files and directories can't be created with long filenames
*/

#define FAT_DEBUG 0

#if FAT_DEBUG
#define FAT_LOG(fmt, ...) LOG_INFO("[FAT][DBG] " fmt, ##__VA_ARGS__)
#else
#define FAT_LOG(fmt, ...) do {} while (0)
#endif

static int read_fat_device(virtual_blockdev_t *device,
                           size_t lba,
                           size_t size,
                           uint8_t *buf)
{
    if (!device || !device->bdev || !buf || device->bdev->block_size == 0)
    {
        return -RES_INVARG;
    }
    if (lba > device->num_blocks || size > device->num_blocks - lba ||
        device->lba_offset > device->bdev->num_blocks ||
        lba > device->bdev->num_blocks - device->lba_offset ||
        size > device->bdev->num_blocks - device->lba_offset - lba)
    {
        return -RES_INVARG;
    }

    for (size_t i = 0; i < size; i++)
    {
        uint64_t current_lba = device->lba_offset + lba + i;
        int rc = device_read_block(current_lba, buf + i * device->bdev->block_size, device->bdev);
        if (rc < 0)
        {
            return rc;
        }
    }
    return 0;
}

static int write_fat_device(virtual_blockdev_t *device, size_t lba, size_t size, const uint8_t *buf)
{
    if (!device || !device->bdev || !buf || device->bdev->block_size == 0)
    {
        return -RES_INVARG;
    }
    if (lba > device->num_blocks || size > device->num_blocks - lba ||
        device->lba_offset > device->bdev->num_blocks ||
        lba > device->bdev->num_blocks - device->lba_offset ||
        size > device->bdev->num_blocks - device->lba_offset - lba)
    {
        return -RES_INVARG;
    }

    for (size_t i = 0; i < size; i++)
    {
        uint64_t current_lba = device->lba_offset + lba + i;
        int rc = device_write_block(current_lba, buf + i * device->bdev->block_size, device->bdev);
        if (rc < 0)
        {
            return rc;
        }
    }
    return 0;
}

uint16_t get_fat32_date()
{
    return 0;
}

uint16_t get_fat32_time()
{
    return 0;
}

uint8_t get_fat32_time_tenth()
{
    return 0;
}

char utf16_to_ascii(const uint16_t c)
{
    if (c <= 0x7F)
    {
        return (char)(c & 0x7F);
    }

    return '?';
}

#define BACKUP_SECTOR_NUM 6
#define ROUND_UP_INT_DIV(x, y) (x + y - 1) / y

#define MAX_FILENAME_LENGTH 256
#define FAT32_EOC_MIN 0x0FFFFFF8U
#define FAT32_INVALID_CLUSTER 0xFFFFFFFFU

#define ATTR_READ_ONLY 0x01
#define ATTR_HIDDEN 0x02
#define ATTR_SYSTEM 0x04
#define ATTR_VOLUME_ID 0x08
#define ATTR_DIRECTORY 0x10
#define ATTR_ARCHIVE 0x20
#define ATTR_LONG_NAME (ATTR_READ_ONLY | ATTR_HIDDEN | ATTR_SYSTEM | ATTR_VOLUME_ID)
#define ATTR_INVALID (0x80 | 0x40 | 0x08)

#define ATTR_READ_ONLY 0x01
#define ATTR_HIDDEN 0x02
#define ATTR_SYSTEM 0x04

typedef struct
{
    uint16_t bytes_per_sector;
    uint8_t sectors_per_cluster;
    uint16_t reserved_sector_count;
    uint8_t num_FATs;
    uint16_t root_entry_count;
    uint16_t total_sectors_16;
    uint8_t media;
    uint16_t FAT_size_16;
    uint16_t sectors_per_track;
    uint16_t num_heads;
    uint32_t hidden_sectors;
    uint32_t total_sectors_32;

    uint32_t FAT_size_32;
    uint16_t ext_flags;
    uint16_t filesystem_version;
    uint32_t root_cluster;
    uint16_t filesystem_info;
    uint16_t backup_boot_sector;
    uint8_t zero1[12];
    uint8_t drive_num;
    uint8_t reserved;
    uint8_t boot_signature;
    uint32_t volume_ID;
    char volume_label[11];
    char filesystem_type[8];
    uint8_t zero2[420];
    uint16_t signature;
} __attribute__((packed)) bios_parameter_block_t;

typedef struct
{
    uint8_t jmp_boot[3];
    char OEM_name[8];
    bios_parameter_block_t bpb;
} __attribute__((packed)) boot_sector_t;

typedef struct
{
    union
    {
        struct
        {

            char name[8];
            char ext[3];
        };
        char nameext[11];
    };

    uint8_t attr;
    uint8_t reserved;
    uint8_t creation_time_tenth;
    uint16_t creation_time;
    uint16_t creation_date;
    uint16_t last_access_date;
    uint16_t first_cluster_hi;
    uint16_t write_time;
    uint16_t write_date;
    uint16_t first_cluster_low;
    uint32_t file_size;
} __attribute__((packed)) directory_entry_t;

typedef struct
{
    uint8_t ord;
    uint16_t name1[5];
    uint8_t attr;
    uint8_t type;
    uint8_t checksum;
    uint16_t name2[6];
    uint16_t first_cluster_low;
    uint16_t name3[2];
} __attribute__((packed)) lfn_directory_entry_t;

int verify_boot_sector(boot_sector_t *boot_sector, uint32_t bytes_per_sector)
{
    if (!boot_sector)
    {
        return -RES_INVARG;
    }
    if (!(boot_sector->jmp_boot[0] == 0xEB && boot_sector->jmp_boot[2] == 0x90) && boot_sector->jmp_boot[0] != 0xE9)
    {
        return -RES_EUNKNOWN;
    }

    if (boot_sector->bpb.bytes_per_sector != bytes_per_sector)
    {
        if (boot_sector->bpb.bytes_per_sector == 512 || boot_sector->bpb.bytes_per_sector == 1024 || boot_sector->bpb.bytes_per_sector == 2048 || boot_sector->bpb.bytes_per_sector == 4096)
        {
            return -2;
        }
        else
        {
            return -3;
        }
    }

    if (boot_sector->bpb.sectors_per_cluster == 0 || (boot_sector->bpb.sectors_per_cluster & (boot_sector->bpb.sectors_per_cluster - 1)) != 0)
    {
        return -4;
    }

    if (boot_sector->bpb.reserved_sector_count == 0)
    {
        return -5;
    }

    if (boot_sector->bpb.root_entry_count != 0)
    {
        return -6;
    }

    if (boot_sector->bpb.total_sectors_16 == 0 && boot_sector->bpb.total_sectors_32 == 0)
    {
        return -7;
    }

    if (boot_sector->bpb.media != 0xF0 && boot_sector->bpb.media < 0xF8)
    {
        return -8;
    }

    if (boot_sector->bpb.FAT_size_16 != 0)
    {
        return -9;
    }

    if (boot_sector->bpb.total_sectors_32 == 0 || boot_sector->bpb.total_sectors_16 != 0)
    {
        return -11;
    }

    if (boot_sector->bpb.filesystem_version != 0)
    {
        return -12;
    }

    if (boot_sector->bpb.root_cluster < 2)
    {
        return -13;
    }

    if (boot_sector->bpb.backup_boot_sector != 0 && boot_sector->bpb.backup_boot_sector != 6)
    {
        return -14;
    }

    if (boot_sector->bpb.reserved != 0)
    {
        return -15;
    }

    if (strncmp(boot_sector->bpb.filesystem_type, "FAT32", 5))
    {
        return -16;
    }

    if (boot_sector->bpb.signature != 0xAA55)
    {
        return -17;
    }

    if (boot_sector->bpb.num_FATs == 0 || boot_sector->bpb.FAT_size_32 == 0 ||
        boot_sector->bpb.sectors_per_cluster > 128)
    {
        return -RES_EUNKNOWN;
    }

    return 0;
}

boot_sector_t *scan_fat(uint32_t bytes_per_sector, virtual_blockdev_t *dev)
{
    if (!dev || !dev->bdev || bytes_per_sector < sizeof(boot_sector_t))
    {
        return NULL;
    }
    boot_sector_t *boot_sector = kmalloc(bytes_per_sector);
    if (!boot_sector || read_fat_device(dev, 0, 1, (uint8_t *)boot_sector) < 0 ||
        verify_boot_sector(boot_sector, bytes_per_sector) < 0)
    {
        kfree(boot_sector);
        return NULL;
    }

    uint64_t total_sectors = boot_sector->bpb.total_sectors_16
                                 ? boot_sector->bpb.total_sectors_16
                                 : boot_sector->bpb.total_sectors_32;
    uint64_t data_start = boot_sector->bpb.reserved_sector_count +
                          (uint64_t)boot_sector->bpb.num_FATs * boot_sector->bpb.FAT_size_32;
    if (data_start >= total_sectors || total_sectors > dev->num_blocks)
    {
        kfree(boot_sector);
        return NULL;
    }
    uint64_t cluster_count = (total_sectors - data_start) / boot_sector->bpb.sectors_per_cluster;
    uint64_t fat_entries = (uint64_t)boot_sector->bpb.FAT_size_32 * bytes_per_sector / sizeof(uint32_t);
    if (cluster_count == 0 || cluster_count + 2 > fat_entries ||
        boot_sector->bpb.root_cluster >= cluster_count + 2)
    {
        kfree(boot_sector);
        return NULL;
    }

    return boot_sector;
}

void free_fat(boot_sector_t *boot_sector)
{
    kfree(boot_sector);
}

static char *fat32_nameext_to_name(const char *nameext, char *filename)
{
    if (nameext[0] == 0x20)
    {
        return NULL;
    }

    size_t file_name_cnt = 0;
    bool before_extension = true;
    bool in_spaces = false;
    bool in_extension = false;

    for (int i = 0; i < 11; i++)
    {
        if (before_extension)
        {
            if (nameext[i] == 0x20)
            {
                before_extension = false;
                in_spaces = true;
                filename[file_name_cnt++] = '.';
            }
            else if (i == 8)
            {
                before_extension = false;
                in_spaces = true;
                filename[file_name_cnt++] = '.';
                filename[file_name_cnt++] = nameext[i];
                in_extension = true;
            }
            else
            {
                filename[file_name_cnt++] = nameext[i];
            }
        }
        else if (in_spaces)
        {
            if (nameext[i] != 0x20)
            {
                in_spaces = false;
                in_extension = true;
                filename[file_name_cnt++] = nameext[i];
            }
        }
        else if (in_extension)
        {
            if (nameext[i] == 0x20)
            {
                break;
            }
            else
            {
                filename[file_name_cnt++] = nameext[i];
            }
        }
    }

    if (strncmp(filename, ".          ", 11) == 0)
    {
        filename[0] = '.';
        filename[1] = '\0';
    }
    else if (strncmp(filename, "..         ", 11) == 0)
    {
        filename[0] = '.';
        filename[1] = '.';
        filename[2] = '\0';
    }

    if (filename[file_name_cnt - 1] == '.')
    {
        file_name_cnt--;
    }
    filename[file_name_cnt] = '\0';

    for (size_t i = 0; i < file_name_cnt; i++)
    {
        if (!isalpha(filename[i]))
        {
            continue;
        }

        filename[i] = tolower(filename[i]);
    }

    return filename;
}

static int is_valid_fat32_filename(const char *filename)
{
    size_t len = strlen(filename);
    if (len == 0 || len > 12)
    {
        // Filename must be non-empty and less than or equal to 12 characters (8.3 format)
        return -RES_EUNKNOWN;
    }

    bool dot_found = false;
    size_t base_length = 0;
    size_t extension_length = 0;
    for (size_t i = 0; i < len; ++i)
    {
        if (filename[i] == '.')
        {
            if (dot_found || i == 0 || i == len - 1)
            {
                return -RES_EUNKNOWN;
            }
            dot_found = true;
        }
        else if (!isalnum(filename[i]) || filename[i] == '/')
        {
            return -RES_EUNKNOWN;
        }
        else if (dot_found)
        {
            extension_length++;
        }
        else
        {
            base_length++;
        }
    }

    if (base_length > 8 || extension_length > 3)
    {
        return -RES_EUNKNOWN;
    }

    return 0;
}

static int name_to_fat32_nameext(const char *filename, char *nameext)
{
    if (is_valid_fat32_filename(filename) < 0)
    {
        return -RES_EUNKNOWN;
    }

    memset(nameext, 0x20, 11);

    size_t len = strlen(filename);
    size_t i = 0;
    size_t j = 0;

    for (; i < len && j < 8 && filename[i] != '.'; ++i, ++j)
    {
        nameext[j] = toupper(filename[i]);
    }

    if (filename[i] == '.')
    {
        ++i;
    }

    for (j = 8; i < len && j < 11; ++i, ++j)
    {
        nameext[j] = toupper(filename[i]);
    }

    return 0;
}

static bool fat32_is_lfn(const directory_entry_t *entry)
{
    return (entry->attr & ATTR_LONG_NAME) == ATTR_LONG_NAME;
}

static void decode_directory_name(directory_entry_t *entries, size_t index, char *filename)
{
    filename[0] = '\0';
    if (index > 0 && fat32_is_lfn(&entries[index - 1]))
    {
        size_t length = 0;
        size_t cursor = index;
        bool done = false;
        while (cursor > 0 && fat32_is_lfn(&entries[cursor - 1]) && length < MAX_FILENAME_LENGTH - 1 && !done)
        {
            const lfn_directory_entry_t *lfn = (const lfn_directory_entry_t *)&entries[--cursor];
            const uint8_t *raw = (const uint8_t *)lfn;
            const size_t offsets[3] = {1, 14, 28};
            const size_t counts[3] = {5, 6, 2};
            for (size_t part = 0; part < 3 && !done; part++)
            {
                for (size_t c = 0; c < counts[part]; c++)
                {
                    uint16_t value;
                    memcpy(&value, raw + offsets[part] + c * sizeof(value), sizeof(value));
                    if (value == 0 || value == 0xFFFF)
                    {
                        done = true;
                        break;
                    }
                    filename[length++] = tolower(utf16_to_ascii(value));
                    if (length >= MAX_FILENAME_LENGTH - 1)
                    {
                        done = true;
                        break;
                    }
                }
            }
        }
        filename[length] = '\0';
        return;
    }

    (void)fat32_nameext_to_name(entries[index].nameext, filename);
}

static bool fat32_names_equal(const char *left, const char *right)
{
    if (!left || !right)
    {
        return false;
    }
    while (*left && *right)
    {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right))
        {
            return false;
        }
        left++;
        right++;
    }
    return *left == *right;
}

static uint64_t fat32_cluster_count(const boot_sector_t *boot_sector)
{
    uint64_t total = boot_sector->bpb.total_sectors_16
                         ? boot_sector->bpb.total_sectors_16
                         : boot_sector->bpb.total_sectors_32;
    uint64_t data_start = boot_sector->bpb.reserved_sector_count +
                          (uint64_t)boot_sector->bpb.num_FATs * boot_sector->bpb.FAT_size_32;
    if (boot_sector->bpb.sectors_per_cluster == 0 || data_start >= total)
    {
        return 0;
    }
    return (total - data_start) / boot_sector->bpb.sectors_per_cluster;
}

static bool fat32_cluster_valid(uint32_t cluster_num, const boot_sector_t *boot_sector)
{
    return cluster_num >= 2 && (uint64_t)cluster_num < fat32_cluster_count(boot_sector) + 2;
}

static int read_cluster(uint32_t cluster_num, uint8_t *buf, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!buf || !fat32_cluster_valid(cluster_num, boot_sector))
    {
        return -RES_INVARG;
    }
    uint64_t data_start = boot_sector->bpb.reserved_sector_count +
                          (uint64_t)boot_sector->bpb.num_FATs * boot_sector->bpb.FAT_size_32;
    uint64_t lba = data_start + (uint64_t)(cluster_num - 2) * boot_sector->bpb.sectors_per_cluster;
    if (lba > SIZE_MAX)
    {
        return -RES_INVARG;
    }
    return read_fat_device(dev, (size_t)lba, boot_sector->bpb.sectors_per_cluster, buf);
}

static int write_cluster(uint32_t cluster_num, const uint8_t *buf, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!buf || !fat32_cluster_valid(cluster_num, boot_sector))
    {
        return -RES_INVARG;
    }
    uint64_t data_start = boot_sector->bpb.reserved_sector_count +
                          (uint64_t)boot_sector->bpb.num_FATs * boot_sector->bpb.FAT_size_32;
    uint64_t lba = data_start + (uint64_t)(cluster_num - 2) * boot_sector->bpb.sectors_per_cluster;
    if (lba > SIZE_MAX)
    {
        return -RES_INVARG;
    }
    return write_fat_device(dev, (size_t)lba, boot_sector->bpb.sectors_per_cluster, buf);
}

static uint32_t read_fat_entry(uint32_t cluster_num, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!fat32_cluster_valid(cluster_num, boot_sector))
    {
        return FAT32_INVALID_CLUSTER;
    }
    uint64_t fat_offset = (uint64_t)cluster_num * sizeof(uint32_t);
    uint64_t sector_offset = fat_offset / boot_sector->bpb.bytes_per_sector;
    size_t lba_offset = (size_t)(fat_offset % boot_sector->bpb.bytes_per_sector);
    if (sector_offset >= boot_sector->bpb.FAT_size_32 || lba_offset + sizeof(uint32_t) > boot_sector->bpb.bytes_per_sector)
    {
        return FAT32_INVALID_CLUSTER;
    }

    uint32_t fat_index = 0;
    if ((boot_sector->bpb.ext_flags & 0x0080) && boot_sector->bpb.num_FATs > 1)
    {
        fat_index = boot_sector->bpb.ext_flags & 0x000F;
        if (fat_index >= boot_sector->bpb.num_FATs)
        {
            return FAT32_INVALID_CLUSTER;
        }
    }
    uint64_t lba = boot_sector->bpb.reserved_sector_count +
                   (uint64_t)fat_index * boot_sector->bpb.FAT_size_32 + sector_offset;
    uint32_t *fat_section = kmalloc(boot_sector->bpb.bytes_per_sector);
    if (!fat_section || lba > SIZE_MAX || read_fat_device(dev, (size_t)lba, 1, (uint8_t *)fat_section) < 0)
    {
        kfree(fat_section);
        return FAT32_INVALID_CLUSTER;
    }

    uint32_t fat_entry;
    memcpy(&fat_entry, (uint8_t *)fat_section + lba_offset, sizeof(fat_entry));
    fat_entry &= 0x0FFFFFFF;

    kfree(fat_section);
    if (fat_entry >= FAT32_EOC_MIN)
    {
        return FAT32_EOC_MIN;
    }
    if (!fat32_cluster_valid(fat_entry, boot_sector))
    {
        return FAT32_INVALID_CLUSTER;
    }
    return fat_entry;
}

static int write_fat_entry(uint32_t cluster_num, uint32_t value, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!fat32_cluster_valid(cluster_num, boot_sector))
    {
        return -RES_INVARG;
    }
    uint64_t fat_offset = (uint64_t)cluster_num * sizeof(uint32_t);
    uint64_t sector_offset = fat_offset / boot_sector->bpb.bytes_per_sector;
    size_t lba_offset = (size_t)(fat_offset % boot_sector->bpb.bytes_per_sector);
    if (sector_offset >= boot_sector->bpb.FAT_size_32 || lba_offset + sizeof(uint32_t) > boot_sector->bpb.bytes_per_sector)
    {
        return -RES_INVARG;
    }

    uint32_t *fat_section = kmalloc(boot_sector->bpb.bytes_per_sector);
    if (!fat_section)
    {
        return -RES_NOMEM;
    }

    uint32_t first_fat = 0;
    uint32_t fat_count = boot_sector->bpb.num_FATs;
    if (boot_sector->bpb.ext_flags & 0x0080)
    {
        first_fat = boot_sector->bpb.ext_flags & 0x000F;
        if (first_fat >= fat_count)
        {
            kfree(fat_section);
            return -RES_INVARG;
        }
        fat_count = 1;
    }

    int status = 0;
    for (uint32_t i = 0; i < fat_count; i++)
    {
        uint32_t fat_index = (boot_sector->bpb.ext_flags & 0x0080) ? first_fat : i;
        uint64_t lba = boot_sector->bpb.reserved_sector_count +
                       (uint64_t)fat_index * boot_sector->bpb.FAT_size_32 + sector_offset;
        if (lba > SIZE_MAX || read_fat_device(dev, (size_t)lba, 1, (uint8_t *)fat_section) < 0)
        {
            status = -RES_EUNKNOWN;
            break;
        }
        uint32_t old_value;
        memcpy(&old_value, (uint8_t *)fat_section + lba_offset, sizeof(old_value));
        uint32_t new_value = (old_value & 0xF0000000) | (value & 0x0FFFFFFF);
        memcpy((uint8_t *)fat_section + lba_offset, &new_value, sizeof(new_value));
        if (write_fat_device(dev, (size_t)lba, 1, (uint8_t *)fat_section) < 0)
        {
            status = -RES_EUNKNOWN;
            break;
        }
    }

    kfree(fat_section);
    return status;
}

static directory_entry_t *find_entry_by_name(const char *name, uint32_t directory_cluster_num, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!name || !fat32_cluster_valid(directory_cluster_num, boot_sector))
    {
        return NULL;
    }
    size_t cluster_size = (size_t)boot_sector->bpb.sectors_per_cluster * boot_sector->bpb.bytes_per_sector;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf)
    {
        return NULL;
    }

    uint32_t current_cluster = directory_cluster_num;
    uint64_t max_clusters = fat32_cluster_count(boot_sector);
    for (uint64_t step = 0; step < max_clusters && fat32_cluster_valid(current_cluster, boot_sector); step++)
    {
        if (read_cluster(current_cluster, cluster_buf, boot_sector, dev) < 0)
        {
            kfree(cluster_buf);
            return NULL;
        }
        directory_entry_t *entries = (directory_entry_t *)cluster_buf;
        size_t count = cluster_size / sizeof(directory_entry_t);
        for (size_t i = 0; i < count; i++)
        {
            if (entries[i].name[0] == 0x00)
            {
                kfree(cluster_buf);
                return NULL;
            }
            if ((uint8_t)entries[i].name[0] == 0xE5 || fat32_is_lfn(&entries[i]) ||
                (entries[i].attr & ATTR_VOLUME_ID))
            {
                continue;
            }

            char filename[MAX_FILENAME_LENGTH];
            decode_directory_name(entries, i, filename);
            if (fat32_names_equal(filename, name))
            {
                directory_entry_t *result = kmalloc(sizeof(*result));
                if (result)
                {
                    memcpy(result, &entries[i], sizeof(*result));
                }
                kfree(cluster_buf);
                return result;
            }
        }

        uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
        if (next == FAT32_EOC_MIN || next == FAT32_INVALID_CLUSTER)
        {
            break;
        }
        current_cluster = next;
    }

    kfree(cluster_buf);
    return NULL;
}

static int modify_direntry_in_directory(const char *name, uint32_t directory_cluster_num, directory_entry_t *new_direntry, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!name || !new_direntry || !fat32_cluster_valid(directory_cluster_num, boot_sector))
    {
        return -RES_INVARG;
    }
    size_t cluster_size = (size_t)boot_sector->bpb.sectors_per_cluster * boot_sector->bpb.bytes_per_sector;
    uint32_t current_cluster = directory_cluster_num;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf)
    {
        return -RES_NOMEM;
    }

    uint64_t max_clusters = fat32_cluster_count(boot_sector);
    for (uint64_t step = 0; step < max_clusters && fat32_cluster_valid(current_cluster, boot_sector); step++)
    {
        if (read_cluster(current_cluster, cluster_buf, boot_sector, dev) < 0)
        {
            kfree(cluster_buf);
            return -RES_EUNKNOWN;
        }
        directory_entry_t *entries = (directory_entry_t *)cluster_buf;
        size_t count = cluster_size / sizeof(directory_entry_t);
        for (size_t i = 0; i < count; i++)
        {
            if (entries[i].name[0] == 0x00)
            {
                kfree(cluster_buf);
                return -RES_EUNKNOWN;
            }

            if ((uint8_t)entries[i].name[0] == 0xE5 || fat32_is_lfn(&entries[i]) ||
                (entries[i].attr & ATTR_VOLUME_ID))
            {
                continue;
            }

            char filename[MAX_FILENAME_LENGTH];
            decode_directory_name(entries, i, filename);
            if (fat32_names_equal(filename, name))
            {
                memcpy(&entries[i], new_direntry, sizeof(directory_entry_t));
                int status = write_cluster(current_cluster, cluster_buf, boot_sector, dev);
                kfree(cluster_buf);
                return status;
            }
        }

        uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
        if (next == FAT32_EOC_MIN || next == FAT32_INVALID_CLUSTER)
        {
            break;
        }
        current_cluster = next;
    }

    kfree(cluster_buf);
    return -RES_EUNKNOWN;
}

static directory_entry_t *find_entry_by_index(size_t index, uint32_t directory_cluster_num, char *filename /*256 bytes*/, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!filename || !fat32_cluster_valid(directory_cluster_num, boot_sector))
    {
        return NULL;
    }
    filename[0] = '\0';
    size_t cluster_size = (size_t)boot_sector->bpb.sectors_per_cluster * boot_sector->bpb.bytes_per_sector;
    uint32_t current_cluster = directory_cluster_num;
    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf)
    {
        return NULL;
    }

    size_t visible_index = 0;
    uint64_t max_clusters = fat32_cluster_count(boot_sector);
    for (uint64_t step = 0; step < max_clusters && fat32_cluster_valid(current_cluster, boot_sector); step++)
    {
        if (read_cluster(current_cluster, cluster_buf, boot_sector, dev) < 0)
        {
            kfree(cluster_buf);
            return NULL;
        }
        directory_entry_t *entries = (directory_entry_t *)cluster_buf;
        size_t count = cluster_size / sizeof(directory_entry_t);
        for (size_t i = 0; i < count; i++)
        {
            if (entries[i].name[0] == 0x00)
            {
                kfree(cluster_buf);
                return NULL;
            }

            if ((uint8_t)entries[i].name[0] == 0xE5 || fat32_is_lfn(&entries[i]) ||
                (entries[i].attr & ATTR_VOLUME_ID))
            {
                continue;
            }

            if (visible_index++ == index)
            {
                decode_directory_name(entries, i, filename);
                directory_entry_t *res = kmalloc(sizeof(directory_entry_t));
                if (res)
                {
                    memcpy(res, &entries[i], sizeof(directory_entry_t));
                }
                kfree(cluster_buf);
                return res;
            }
        }

        uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
        if (next == FAT32_EOC_MIN || next == FAT32_INVALID_CLUSTER)
        {
            break;
        }
        current_cluster = next;
    }

    kfree(cluster_buf);
    return NULL;
}

static directory_entry_t *direntry_from_path(const char *path,
                                             boot_sector_t *boot_sector,
                                             virtual_blockdev_t *dev)
{
    if (!path || !boot_sector)
    {
        return NULL;
    }
    FAT_LOG("resolve path='%s'", path);
    char *path_cpy = strdup(path);
    if (!path_cpy)
    {
        return NULL;
    }
    char *pch = strtok(path_cpy, "/");

    uint32_t current_cluster = boot_sector->bpb.root_cluster;
    directory_entry_t *direntry = (directory_entry_t *)1;
    FAT_LOG("start at root cluster=%u", current_cluster);

    while (pch != NULL)
    {
        FAT_LOG("looking for component='%s' in cluster=%u",
                pch, current_cluster);

        direntry = find_entry_by_name(pch, current_cluster,
                                      boot_sector, dev);

        if (!direntry)
        {
            FAT_LOG("component '%s' NOT FOUND", pch);
            kfree(path_cpy);
            return NULL;
        }

        char *next_component = strtok(NULL, "/");
        if (next_component)
        {
            if ((direntry->attr & ATTR_DIRECTORY) == 0)
            {
                kfree(direntry);
                kfree(path_cpy);
                return NULL;
            }
            uint32_t next = (((uint32_t)direntry->first_cluster_hi) << 16) |
                            (uint32_t)direntry->first_cluster_low;
            if (!fat32_cluster_valid(next, boot_sector))
            {
                kfree(direntry);
                kfree(path_cpy);
                return NULL;
            }
            current_cluster = next;
            kfree(direntry);
            direntry = NULL;
        }

        pch = next_component;
    }

    kfree(path_cpy);
    return direntry;
}

char *get_parent_directory(const char *path)
{
    if (path == NULL)
    {
        return NULL;
    }

    size_t len = strlen(path);
    if (len == 0)
    {
        return strdup("");
    }

    while (len > 0 && path[len - 1] == '/')
    {
        len--;
    }

    const char *last_slash = memrchr(path, '/', len);
    if (last_slash == NULL)
    {
        return strdup("");
    }

    size_t parent_len = last_slash - path + 1;

    char *parent_dir = (char *)kmalloc(parent_len + 1);
    if (parent_dir == NULL)
    {
        return NULL;
    }

    strncpy(parent_dir, path, parent_len);
    parent_dir[parent_len] = '\0';

    return parent_dir;
}

char *get_filename(const char *path)
{
    if (path == NULL)
    {
        return NULL;
    }

    const char *last_slash = strrchr(path, '/');
    if (last_slash == NULL)
    {
        return strdup(path);
    }
    else if (*(last_slash + 1) == '\0')
    {
        return strdup("");
    }
    else
    {
        return strdup(last_slash + 1);
    }
}

static uint32_t first_cluster_from_direntry(directory_entry_t *direntry, boot_sector_t *boot_sector)
{
    if ((uintptr_t)direntry == 1)
    {
        return boot_sector->bpb.root_cluster;
    }
    return (((uint32_t)direntry->first_cluster_hi) << 16) | ((uint32_t)direntry->first_cluster_low);
}

static uint32_t first_cluster_from_path(const char *path, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (strcmp(path, "/") == 0) // TODO: find a more 'bulletproof' way to check (ignore whitespace, ...)
    {
        return boot_sector->bpb.root_cluster;
    }

    directory_entry_t *direntry = direntry_from_path(path, boot_sector, dev);
    if (!direntry)
    {
        return FAT32_INVALID_CLUSTER;
    }

    uint32_t cluster = first_cluster_from_direntry(direntry, boot_sector);
    if ((uintptr_t)direntry != 1)
    {
        kfree(direntry);
    }
    return fat32_cluster_valid(cluster, boot_sector) ? cluster : FAT32_INVALID_CLUSTER;
}

static int modify_direntry(const char *path, directory_entry_t *new_direntry, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    directory_entry_t *direntry = (directory_entry_t *)1;

    char *new_path = get_parent_directory(path);
    if (new_path == NULL)
    {
        return -RES_EUNKNOWN;
    }
    char *pch = strtok(new_path, "/");

    uint32_t current_cluster = boot_sector->bpb.root_cluster;
    while (pch != NULL)
    {
        direntry = find_entry_by_name(pch, current_cluster, boot_sector, dev);
        if (!direntry)
        {
            kfree(new_path);
            return -RES_EUNKNOWN;
        }
        if ((direntry->attr & ATTR_DIRECTORY) == 0)
        {
            kfree(direntry);
            kfree(new_path);
            return -RES_EUNKNOWN;
        }
        current_cluster = (((uint32_t)direntry->first_cluster_hi) << 16) | ((uint32_t)direntry->first_cluster_low);
        if (!fat32_cluster_valid(current_cluster, boot_sector))
        {
            kfree(direntry);
            kfree(new_path);
            return -RES_EUNKNOWN;
        }
        pch = strtok(NULL, "/");
        if (pch != NULL)
        {
            kfree(direntry);
            direntry = NULL;
        }
    }
    kfree(new_path);

    char *path_end = get_filename(path);
    if (path_end == NULL)
    {
        if ((uintptr_t)direntry != 1)
        {
            kfree(direntry);
        }
        return -RES_EUNKNOWN;
    }

    int status = modify_direntry_in_directory(path_end, first_cluster_from_direntry(direntry, boot_sector), new_direntry, boot_sector, dev);
    if (status < 0)
    {
        kfree(path_end);
        if ((uintptr_t)direntry != 1)
        {
            kfree(direntry);
        }
        return status;
    }

    kfree(path_end);
    if ((uintptr_t)direntry != 1)
    {
        kfree(direntry);
    }

    return 0;
}

static uint32_t allocate_new_cluster(uint32_t last_cluster, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    bool has_last_cluster = last_cluster != FAT32_EOC_MIN;
    if (has_last_cluster && !fat32_cluster_valid(last_cluster, boot_sector))
    {
        return FAT32_INVALID_CLUSTER;
    }

    size_t bytes_per_sector = boot_sector->bpb.bytes_per_sector;
    size_t entries_per_sector = bytes_per_sector / sizeof(uint32_t);
    uint64_t cluster_limit = fat32_cluster_count(boot_sector) + 2;
    uint8_t *fat_sector = kmalloc(bytes_per_sector);
    if (!fat_sector)
    {
        return FAT32_INVALID_CLUSTER;
    }

    uint32_t fat_index = 0;
    if (boot_sector->bpb.ext_flags & 0x0080)
    {
        fat_index = boot_sector->bpb.ext_flags & 0x000F;
        if (fat_index >= boot_sector->bpb.num_FATs)
        {
            kfree(fat_sector);
            return FAT32_INVALID_CLUSTER;
        }
    }

    uint32_t new_cluster = FAT32_INVALID_CLUSTER;
    for (uint32_t sector = 0; sector < boot_sector->bpb.FAT_size_32 && new_cluster == FAT32_INVALID_CLUSTER; sector++)
    {
        uint64_t lba = boot_sector->bpb.reserved_sector_count +
                       (uint64_t)fat_index * boot_sector->bpb.FAT_size_32 + sector;
        if (lba > SIZE_MAX || read_fat_device(dev, (size_t)lba, 1, fat_sector) < 0)
        {
            break;
        }
        for (size_t i = 0; i < entries_per_sector; i++)
        {
            uint64_t candidate = (uint64_t)sector * entries_per_sector + i;
            if (candidate < 2 || candidate >= cluster_limit)
            {
                continue;
            }
            uint32_t value;
            memcpy(&value, fat_sector + i * sizeof(uint32_t), sizeof(value));
            if ((value & 0x0FFFFFFF) == 0)
            {
                new_cluster = (uint32_t)candidate;
                break;
            }
        }
    }

    kfree(fat_sector);
    if (new_cluster == FAT32_INVALID_CLUSTER || write_fat_entry(new_cluster, FAT32_EOC_MIN, boot_sector, dev) < 0)
    {
        return FAT32_INVALID_CLUSTER;
    }
    if (has_last_cluster && write_fat_entry(last_cluster, new_cluster, boot_sector, dev) < 0)
    {
        (void)write_fat_entry(new_cluster, 0, boot_sector, dev);
        return FAT32_INVALID_CLUSTER;
    }
    return new_cluster;
}

static int free_cluster_chain(uint32_t first_cluster, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    uint32_t current_cluster = first_cluster;
    uint64_t max_clusters = fat32_cluster_count(boot_sector);
    for (uint64_t step = 0; step < max_clusters; step++)
    {
        if (!fat32_cluster_valid(current_cluster, boot_sector))
        {
            return -RES_EUNKNOWN;
        }
        uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
        if (next == FAT32_INVALID_CLUSTER)
        {
            return -RES_EUNKNOWN;
        }
        if (write_fat_entry(current_cluster, 0, boot_sector, dev) < 0)
        {
            return -RES_EUNKNOWN;
        }
        if (next == FAT32_EOC_MIN)
        {
            return 0;
        }
        current_cluster = next;
    }
    return -RES_EUNKNOWN;
}

int new_direntry_in_cluster(const char *dir_path, directory_entry_t *new_direntry, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    uint32_t current_cluster = first_cluster_from_path(dir_path, boot_sector, dev);
    if (current_cluster == FAT32_INVALID_CLUSTER)
    {
        return -RES_EUNKNOWN;
    }

    uint32_t bytes_per_cluster = boot_sector->bpb.sectors_per_cluster * boot_sector->bpb.bytes_per_sector;
    uint8_t *cluster_buf = kmalloc(bytes_per_cluster);

    if (!cluster_buf)
    {
        return -RES_NOMEM;
    }

    uint32_t old_cluster = current_cluster;
    bool reached_end = false;
    uint64_t max_clusters = fat32_cluster_count(boot_sector);
    for (uint64_t step = 0; step < max_clusters && fat32_cluster_valid(current_cluster, boot_sector); step++)
    {
        old_cluster = current_cluster;
        if (read_cluster(current_cluster, cluster_buf, boot_sector, dev) < 0)
        {
            kfree(cluster_buf);
            return -RES_EUNKNOWN;
        }

        for (size_t offset = 0; offset < bytes_per_cluster; offset += sizeof(directory_entry_t))
        {
            directory_entry_t *entry = (directory_entry_t *)(cluster_buf + offset);

            if (entry->name[0] == 0x00 || (uint8_t)entry->name[0] == 0xE5)
            {
                memcpy(entry, new_direntry, sizeof(directory_entry_t));

                int status = write_cluster(current_cluster, cluster_buf, boot_sector, dev);
                kfree(cluster_buf);
                return status;
            }
        }

        uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
        if (next == FAT32_EOC_MIN)
        {
            reached_end = true;
            break;
        }
        if (next == FAT32_INVALID_CLUSTER)
        {
            kfree(cluster_buf);
            return -RES_EUNKNOWN;
        }
        current_cluster = next;
    }

    if (!reached_end)
    {
        kfree(cluster_buf);
        return -RES_EUNKNOWN;
    }

    uint32_t new_cluster = allocate_new_cluster(old_cluster, boot_sector, dev);
    if (new_cluster == FAT32_INVALID_CLUSTER)
    {
        kfree(cluster_buf);
        return -RES_EUNKNOWN;
    }

    memset(cluster_buf, 0, bytes_per_cluster);
    memcpy(cluster_buf, new_direntry, sizeof(directory_entry_t));

    int status = write_cluster(new_cluster, cluster_buf, boot_sector, dev);

    kfree(cluster_buf);
    return status;
}

int read_fat32(const char *path, boot_sector_t *boot_sector, virtual_blockdev_t *dev, size_t offset, size_t size, uint8_t *buffer)
{
    if (!path || !boot_sector || !dev || (size != 0 && !buffer))
    {
        return -RES_INVARG;
    }
    FAT_LOG("READ path='%s' offset=%zu size=%zu", path, offset, size);
    directory_entry_t *direntry = direntry_from_path(path, boot_sector, dev);

    if (!direntry || (uintptr_t)direntry == 1)
    {
        FAT_LOG("READ FAIL: direntry_from_path returned NULL");
        return -RES_EUNKNOWN;
    }

    FAT_LOG("READ direntry attr=0x%02x size=%u first_hi=0x%04x first_lo=0x%04x",
            direntry->attr,
            direntry->file_size,
            direntry->first_cluster_hi,
            direntry->first_cluster_low);

    if (direntry->attr & ATTR_DIRECTORY)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    if (offset >= direntry->file_size)
    {
        kfree(direntry);
        return 0;
    }

    if (size > (size_t)direntry->file_size - offset)
        size = direntry->file_size - offset;

    uint32_t current_cluster =
        ((uint32_t)direntry->first_cluster_hi << 16) |
         (uint32_t)direntry->first_cluster_low;

    kfree(direntry);

    uint32_t bytes_per_cluster =
        boot_sector->bpb.sectors_per_cluster *
        boot_sector->bpb.bytes_per_sector;

    uint8_t *cluster_buf = kmalloc(bytes_per_cluster);
    if (!cluster_buf)
        return -RES_NOMEM;
    if (!fat32_cluster_valid(current_cluster, boot_sector))
    {
        kfree(cluster_buf);
        return -RES_EUNKNOWN;
    }

    size_t cluster_index  = offset / bytes_per_cluster;
    size_t cluster_offset = offset % bytes_per_cluster;

    for (size_t i = 0; i < cluster_index; i++)
    {
        uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
        if (next == FAT32_EOC_MIN || next == FAT32_INVALID_CLUSTER)
        {
            kfree(cluster_buf);
            return -RES_EUNKNOWN;
        }
        current_cluster = next;
    }

    size_t remaining = size;
    size_t buffer_index = 0;

    while (remaining && fat32_cluster_valid(current_cluster, boot_sector))
    {
        if (read_cluster(current_cluster, cluster_buf, boot_sector, dev) < 0)
        {
            kfree(cluster_buf);
            return -RES_EUNKNOWN;
        }

        size_t cpy = bytes_per_cluster - cluster_offset;

        if (cpy > remaining)
            cpy = remaining;

        memcpy(buffer + buffer_index,
               cluster_buf + cluster_offset,
               cpy);

        buffer_index += cpy;
        remaining -= cpy;
        cluster_offset = 0;

        if (remaining)
        {
            uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
            if (next == FAT32_EOC_MIN || next == FAT32_INVALID_CLUSTER)
            {
                kfree(cluster_buf);
                return -RES_EUNKNOWN;
            }
            current_cluster = next;
        }
    }

    kfree(cluster_buf);
    return remaining == 0 ? 0 : -RES_EUNKNOWN;
}

int write_fat32(const char *path, boot_sector_t *boot_sector, virtual_blockdev_t *dev,
                size_t offset, size_t size, const uint8_t *buffer)
{
    if (!path || !boot_sector || !dev || (size != 0 && !buffer) ||
        size > UINT32_MAX || offset > UINT32_MAX || size > UINT32_MAX - offset)
    {
        return -RES_INVARG;
    }
    if (size == 0)
    {
        return 0;
    }

    directory_entry_t *direntry = direntry_from_path(path, boot_sector, dev);
    if (direntry == NULL || (uintptr_t)direntry == 1)
    {
        return -RES_EUNKNOWN;
    }
    if ((direntry->attr & ATTR_DIRECTORY) == ATTR_DIRECTORY)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }
    if (direntry->attr & ATTR_READ_ONLY)
    {
        kfree(direntry);
        return -RES_ACCESS_DENIED;
    }

    size_t filesize = direntry->file_size;
    if (offset > filesize)
    {
        kfree(direntry);
        return -RES_INVARG;
    }
    uint32_t first_cluster = first_cluster_from_direntry(direntry, boot_sector);
    uint32_t cluster_size = boot_sector->bpb.sectors_per_cluster * boot_sector->bpb.bytes_per_sector;
    if (cluster_size == 0)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    uint8_t *cluster_buf = kmalloc(cluster_size);
    if (!cluster_buf)
    {
        kfree(direntry);
        return -RES_NOMEM;
    }

    bool new_cluster = false;
    if (!fat32_cluster_valid(first_cluster, boot_sector))
    {
        if (filesize != 0)
        {
            kfree(cluster_buf);
            kfree(direntry);
            return -RES_EUNKNOWN;
        }
        first_cluster = allocate_new_cluster(FAT32_EOC_MIN, boot_sector, dev);
        if (first_cluster == FAT32_INVALID_CLUSTER)
        {
            kfree(cluster_buf);
            kfree(direntry);
            return -RES_NOMEM;
        }
        direntry->first_cluster_hi = (uint16_t)(first_cluster >> 16);
        direntry->first_cluster_low = (uint16_t)first_cluster;
        new_cluster = true;
    }

    size_t cluster_index = offset / cluster_size;
    size_t cluster_offset = offset % cluster_size;
    uint32_t current_cluster = first_cluster;
    for (size_t i = 0; i < cluster_index; i++)
    {
        uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
        if (next == FAT32_EOC_MIN)
        {
            next = allocate_new_cluster(current_cluster, boot_sector, dev);
            if (next == FAT32_INVALID_CLUSTER)
            {
                kfree(direntry);
                kfree(cluster_buf);
                return -RES_NOMEM;
            }
            new_cluster = true;
        }
        else if (next == FAT32_INVALID_CLUSTER)
        {
            kfree(direntry);
            kfree(cluster_buf);
            return -RES_EUNKNOWN;
        }
        current_cluster = next;
    }

    size_t remaining = size;
    size_t source_offset = 0;
    while (remaining > 0)
    {
        if (new_cluster)
        {
            memset(cluster_buf, 0, cluster_size);
        }
        else if (read_cluster(current_cluster, cluster_buf, boot_sector, dev) < 0)
        {
            kfree(direntry);
            kfree(cluster_buf);
            return -RES_EUNKNOWN;
        }

        size_t to_copy = cluster_size - cluster_offset;
        if (to_copy > remaining)
        {
            to_copy = remaining;
        }
        memcpy(cluster_buf + cluster_offset, buffer + source_offset, to_copy);
        if (write_cluster(current_cluster, cluster_buf, boot_sector, dev) < 0)
        {
            kfree(direntry);
            kfree(cluster_buf);
            return -RES_EUNKNOWN;
        }
        remaining -= to_copy;
        source_offset += to_copy;
        cluster_offset = 0;
        new_cluster = false;

        if (remaining > 0)
        {
            uint32_t next = read_fat_entry(current_cluster, boot_sector, dev);
            if (next == FAT32_EOC_MIN)
            {
                next = allocate_new_cluster(current_cluster, boot_sector, dev);
                if (next == FAT32_INVALID_CLUSTER)
                {
                    kfree(direntry);
                    kfree(cluster_buf);
                    return -RES_NOMEM;
                }
                new_cluster = true;
            }
            else if (next == FAT32_INVALID_CLUSTER)
            {
                kfree(direntry);
                kfree(cluster_buf);
                return -RES_EUNKNOWN;
            }
            current_cluster = next;
        }
    }

    kfree(cluster_buf);

    size_t end = offset + size;
    if (end > filesize)
    {
        direntry->file_size = (uint32_t)end;
    }
    direntry->write_date = get_fat32_date();
    direntry->write_time = get_fat32_time();
    direntry->last_access_date = get_fat32_date();

    if (modify_direntry(path, direntry, boot_sector, dev) < 0)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    kfree(direntry);
    return 0;
}

#define FS_FILE 0x01
#define FS_DIRECTORY 0x02
#define FS_SYMLINK 0x03

#define MASK_READONLY 1 << 1
#define MASK_HIDDEN 1 << 2
#define MASK_SYSTEM 1 << 3

typedef struct
{
    size_t filesize;
    uint32_t mask;
    uint16_t creation_time;
    uint16_t creation_date;
    uint16_t write_time;
    uint16_t write_date;
    uint16_t last_access_date;
    uint32_t flags;
} file_info_t;

file_info_t *stat_fat32(file_info_t *file_info, const char *path, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!file_info || !path)
    {
        return NULL;
    }
    directory_entry_t *direntry = direntry_from_path(path, boot_sector, dev);
    if (direntry == NULL)
    {
        return NULL;
    }

    if ((uintptr_t)direntry == 1)
    {
        memset(file_info, 0, sizeof(*file_info));
        file_info->flags = FS_DIRECTORY;
        file_info->mask = MASK_SYSTEM;

        return file_info;
    }

    bool is_dir = (direntry->attr & ATTR_DIRECTORY) == ATTR_DIRECTORY;

    memset(file_info, 0x00, sizeof(file_info_t));

    file_info->creation_time = direntry->creation_time;
    file_info->creation_date = direntry->creation_date;
    file_info->write_time = direntry->write_time;
    file_info->write_date = direntry->write_date;
    file_info->last_access_date = direntry->last_access_date;
    file_info->mask = 0;

    if ((direntry->attr & ATTR_READ_ONLY) == ATTR_READ_ONLY)
    {
        file_info->mask |= MASK_READONLY;
    }

    if (direntry->attr & ATTR_HIDDEN)
    {
        file_info->mask |= MASK_HIDDEN;
    }

    if (direntry->attr & ATTR_SYSTEM)
    {
        file_info->mask |= MASK_SYSTEM;
    }

    if (is_dir)
    {
        file_info->flags |= FS_DIRECTORY;
    }
    else
    {
        file_info->flags |= FS_FILE;
        file_info->filesize = direntry->file_size;
    }

    kfree(direntry);

    return file_info;
}

size_t readdir_fat32(char *res, const char *path, size_t index, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    if (!res || !path)
    {
        return 0;
    }
    uint32_t cluster = first_cluster_from_path(path, boot_sector, dev);
    if (cluster == FAT32_INVALID_CLUSTER)
    {
        return 0;
    }

    if (cluster != boot_sector->bpb.root_cluster)
    {
        index += 2; // skip . and ..
    }

    if (cluster != boot_sector->bpb.root_cluster)
    {
        directory_entry_t *direntry = direntry_from_path(path, boot_sector, dev);
        if (!direntry || (uintptr_t)direntry == 1 || (direntry->attr & ATTR_DIRECTORY) == 0)
        {
            if (direntry && (uintptr_t)direntry != 1)
            {
                kfree(direntry);
            }
            return 0;
        }
        kfree(direntry);
    }

    char filename[256];
    directory_entry_t *direntry = find_entry_by_index(index, cluster, filename, boot_sector, dev);
    if (!direntry)
    {
        return 0;
    }

    kfree(direntry);

    strcpy(res, filename);
    return strlen(filename);
}

int clear_fat32(const char *path, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    directory_entry_t *direntry = direntry_from_path(path, boot_sector, dev);
    if (direntry == NULL || (uintptr_t)direntry == 1)
    {
        return -RES_EUNKNOWN;
    }
    if ((direntry->attr & ATTR_DIRECTORY) == ATTR_DIRECTORY)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    uint32_t first_cluster = first_cluster_from_direntry(direntry, boot_sector);
    if (fat32_cluster_valid(first_cluster, boot_sector) &&
        free_cluster_chain(first_cluster, boot_sector, dev) < 0)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    direntry->file_size = 0;
    direntry->first_cluster_hi = 0;
    direntry->first_cluster_low = 0;
    direntry->write_date = get_fat32_date();
    direntry->write_time = get_fat32_time();
    direntry->last_access_date = get_fat32_date();

    if (modify_direntry(path, direntry, boot_sector, dev) < 0)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    kfree(direntry);
    return 0;
}

int write_mask_fat32(const char *path, uint32_t mask, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    directory_entry_t *direntry = direntry_from_path(path, boot_sector, dev);
    if (direntry == NULL || (uintptr_t)direntry == 1)
    {
        return -RES_EUNKNOWN;
    }

    uint8_t attr = 0;
    if ((mask & MASK_READONLY) == MASK_READONLY)
    {
        attr |= ATTR_READ_ONLY;
    }
    if ((mask & MASK_HIDDEN) == MASK_HIDDEN)
    {
        attr |= ATTR_HIDDEN;
    }
    if ((mask & MASK_SYSTEM) == MASK_SYSTEM)
    {
        attr |= ATTR_SYSTEM;
    }

    attr |= direntry->attr & (ATTR_DIRECTORY | ATTR_ARCHIVE);
    if (direntry->attr == attr)
    {
        kfree(direntry);
        return 0;
    }

    direntry->attr = attr;
    if (modify_direntry(path, direntry, boot_sector, dev) < 0)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    kfree(direntry);
    return 0;
}

int create_fat32(const char *path, uint32_t mask, uint32_t flags, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    file_info_t info;
    if (stat_fat32(&info, path, boot_sector, dev) != NULL)
    {
        return -RES_EUNKNOWN; // file exists
    }

    directory_entry_t new_direntry;

    char *filename = get_filename(path);
    if (!filename)
    {
        return -RES_EUNKNOWN;
    }

    if (name_to_fat32_nameext(filename, new_direntry.nameext) < 0)
    {
        kfree(filename);
        return -RES_EUNKNOWN;
    }

    kfree(filename);

    uint8_t attr = 0;
    if ((mask & MASK_READONLY) == MASK_READONLY)
    {
        attr |= ATTR_READ_ONLY;
    }
    if ((mask & MASK_HIDDEN) == MASK_HIDDEN)
    {
        attr |= ATTR_HIDDEN;
    }
    if ((mask & MASK_SYSTEM) == MASK_SYSTEM)
    {
        attr |= ATTR_SYSTEM;
    }
    if (flags == FS_DIRECTORY)
    {
        attr |= ATTR_DIRECTORY;
    }

    uint32_t first_cluster = allocate_new_cluster(0x0FFFFFF8, boot_sector, dev);
    if (first_cluster == FAT32_INVALID_CLUSTER)
    {
        return -RES_EUNKNOWN;
    }

    new_direntry.attr = attr;
    new_direntry.reserved = 0;
    new_direntry.creation_time_tenth = get_fat32_time_tenth();
    new_direntry.creation_time = get_fat32_time();
    new_direntry.creation_date = get_fat32_date();
    new_direntry.last_access_date = get_fat32_date();
    new_direntry.first_cluster_hi = (uint16_t)((first_cluster >> 16) & 0xFFFF);
    new_direntry.first_cluster_low = (uint16_t)(first_cluster & 0xFFFF);
    new_direntry.write_time = get_fat32_time();
    new_direntry.write_date = get_fat32_date();
    new_direntry.file_size = 0;

    char *dirpath = get_parent_directory(path);
    if (!dirpath)
    {
        (void)free_cluster_chain(first_cluster, boot_sector, dev);
        return -RES_EUNKNOWN;
    }

    if (new_direntry_in_cluster(dirpath, &new_direntry, boot_sector, dev) < 0)
    {
        kfree(dirpath);
        (void)free_cluster_chain(first_cluster, boot_sector, dev);
        return -RES_EUNKNOWN;
    }

    kfree(dirpath);
    return 0;
}

int delete_fat32(const char *path, boot_sector_t *boot_sector, virtual_blockdev_t *dev)
{
    directory_entry_t *direntry = direntry_from_path(path, boot_sector, dev);
    if (direntry == NULL || (uintptr_t)direntry == 1)
    {
        return -RES_EUNKNOWN;
    }
    if ((direntry->attr & ATTR_DIRECTORY) == ATTR_DIRECTORY)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    uint32_t first_cluster = first_cluster_from_direntry(direntry, boot_sector);
    if (fat32_cluster_valid(first_cluster, boot_sector) &&
        free_cluster_chain(first_cluster, boot_sector, dev) < 0)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    char *dirpath = get_parent_directory(path);
    if (!dirpath)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    uint32_t directory_cluster = first_cluster_from_path(dirpath, boot_sector, dev);
    if (directory_cluster == FAT32_INVALID_CLUSTER)
    {
        kfree(dirpath);
        kfree(direntry);
        return -RES_EUNKNOWN;
    }
    kfree(dirpath);

    char *filename = get_filename(path);
    if (!filename)
    {
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    directory_entry_t new_direntry = *direntry;
    new_direntry.name[0] = 0xE5;
    new_direntry.first_cluster_hi = 0;
    new_direntry.first_cluster_low = 0;
    new_direntry.file_size = 0;

    if (modify_direntry_in_directory(filename, directory_cluster, &new_direntry, boot_sector, dev) < 0)
    {
        kfree(filename);
        kfree(direntry);
        return -RES_EUNKNOWN;
    }

    kfree(filename);
    kfree(direntry);

    return 0;
}

stream_t *fat32_open(const char *path, uint8_t action, mount_node_t *mount)
{
    if (!path || !mount || !mount->fs_data || strlen(path) >= MAX_PATH || action > OPEN_ACTION_CREATE)
    {
        return NULL;
    }

    file_node_t *node = kmalloc(sizeof(file_node_t));
    if (!node)
    {
        return NULL;
    }

    if (action == OPEN_ACTION_CREATE)
    {
        if (create_fat32(path, 0, FS_FILE, (boot_sector_t *)mount->fs_data, mount->vbdev) < 0)
        {
            kfree(node);
            return NULL;
        }
    }
    else if (action == OPEN_ACTION_CLEAR)
    {
        if (clear_fat32(path, (boot_sector_t *)mount->fs_data, mount->vbdev) < 0)
        {
            kfree(node);
            return NULL;
        }
    }

    file_info_t info;
    if (!stat_fat32(&info, path, (boot_sector_t *)mount->fs_data, mount->vbdev))
    {
        kfree(node);
        return NULL;
    }

    node->filesize = info.filesize;
    node->mask = info.mask;
    node->creation_time = info.creation_time;
    node->creation_date = info.creation_date;
    node->write_time = info.write_time;
    node->write_date = info.write_date;
    node->last_access_date = info.last_access_date;
    node->flags = info.flags;
    node->_data = 0; // TODO: maybe cache cluster number here

    node->offset = 0;
    node->fs = mount->fs;
    node->mount = mount;
    strcpy(node->local_path, path);

    stream_t *stream = stream_create_file(node, mount);
    if (!stream)
    {
        kfree(node);
    }
    return stream;
}

int fat32_close(stream_t *stream)
{
    if (!stream || stream->type != STREAM_TYPE_FILE)
    {
        return -RES_EUNKNOWN;
    }

    kfree(stream->node);

    return 0;
}

int fat32_read(stream_t *stream, size_t size, uint8_t *buf)
{
    if (!stream || stream->type != STREAM_TYPE_FILE || !stream->node || !stream->mount)
    {
        return -RES_INVARG;
    }
    size_t read_size = size;
    if (stream->node->offset >= stream->node->filesize)
    {
        read_size = 0;
    }
    else if (read_size > stream->node->filesize - stream->node->offset)
    {
        read_size = stream->node->filesize - stream->node->offset;
    }
    if (read_fat32(stream->node->local_path, (boot_sector_t *)stream->mount->fs_data, stream->mount->vbdev, stream->node->offset, read_size, buf) < 0)
    {
        return -RES_EUNKNOWN;
    }

    stream->node->offset += read_size;
    return 0;
}

int fat32_write(stream_t *stream, size_t size, const uint8_t *buf)
{
    if (!stream || stream->type != STREAM_TYPE_FILE || !stream->node || !stream->mount)
    {
        return -RES_INVARG;
    }
    if (write_fat32(stream->node->local_path, (boot_sector_t *)stream->mount->fs_data, stream->mount->vbdev, stream->node->offset, size, buf) < 0)
    {
        return -RES_EUNKNOWN;
    }

    stream->node->offset += size;
    if (stream->node->offset > stream->node->filesize)
    {
        stream->node->filesize = stream->node->offset;
    }
    return 0;
}

int fat32_readdir(stream_t *stream, int index, char *path, size_t path_capacity)
{
    if (!stream || stream->type != STREAM_TYPE_FILE || !stream->node || !stream->mount ||
        !path || path_capacity == 0 || index < 0)
    {
        return -RES_INVARG;
    }

    char filename[MAX_FILENAME_LENGTH];
    if (readdir_fat32(filename, stream->node->local_path, (size_t)index,
                      (boot_sector_t *)stream->mount->fs_data, stream->mount->vbdev) == 0)
    {
        return -RES_EUNKNOWN;
    }

    char *mount_path = vfs_get_mount_path(stream->mount);
    if (!mount_path)
    {
        return -RES_NOMEM;
    }
    size_t len = 0;
    size_t mount_len = strlen(mount_path);
    const char *local_path = stream->node->local_path;
    if (mount_len > 0 && mount_path[mount_len - 1] == '/' && local_path[0] == '/')
    {
        local_path++;
    }
    if (mount_len > 0 && mount_path[mount_len - 1] != '/' && local_path[0] != '/')
    {
        if (len + 1 >= path_capacity)
        {
            kfree(mount_path);
            return -RES_OVERFLOW;
        }
        path[len++] = '/';
    }
    size_t local_len = strlen(local_path);
    if (local_len >= path_capacity - len)
    {
        kfree(mount_path);
        return -RES_OVERFLOW;
    }
    memcpy(path + len, local_path, local_len);
    len += local_len;
    if (len > 0 && path[len - 1] != '/')
    {
        if (len + 1 >= path_capacity)
        {
            kfree(mount_path);
            return -RES_OVERFLOW;
        }
        path[len++] = '/';
    }
    size_t filename_len = strlen(filename);
    if (filename_len >= path_capacity - len)
    {
        kfree(mount_path);
        return -RES_OVERFLOW;
    }
    memcpy(path + len, filename, filename_len + 1);
    kfree(mount_path);

    return 0;
}

int fat32_delete(stream_t *stream)
{
    if (!stream || stream->type != STREAM_TYPE_FILE || !stream->node || !stream->mount)
    {
        return -RES_INVARG;
    }
    if (delete_fat32(stream->node->local_path, (boot_sector_t *)stream->mount->fs_data, stream->mount->vbdev) < 0)
    {
        return -RES_EUNKNOWN;
    }

    return 0;
}

void *fat32_init(virtual_blockdev_t *bdev)
{
    if (!bdev || !bdev->bdev)
    {
        return NULL;
    }

    return (void *)scan_fat(bdev->bdev->block_size, bdev);
}

int fat32_free(virtual_blockdev_t *bdev, void *data)
{
    (void)bdev;
    if (!data)
    {
        return -RES_EUNKNOWN;
    }

    free_fat((boot_sector_t *)data);
    return 0;
}

int fat32_test(virtual_blockdev_t *bdev)
{
    if (!bdev || !bdev->bdev || bdev->bdev->block_size < sizeof(boot_sector_t))
    {
        return -RES_ETEST;
    }

    uint8_t *sector = kmalloc(bdev->bdev->block_size);
    if (!sector)
    {
        return -RES_NOMEM;
    }
    if (read_fat_device(bdev, 0, 1, sector) < 0 ||
        verify_boot_sector((boot_sector_t *)sector, bdev->bdev->block_size) < 0)
    {
        kfree(sector);
        return -RES_ETEST;
    }
    kfree(sector);

    return 0;
}
