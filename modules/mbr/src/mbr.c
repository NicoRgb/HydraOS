#include <mbr.h>
#include <kernel/kmm.h>
#include <kernel/string.h>

typedef struct
{
    uint8_t bootable;
    uint8_t start_chs[3];
    uint8_t partition_type;
    uint8_t end_chs[3];

    uint32_t start_lba;
    uint32_t length;
} __attribute__((packed)) partition_table_entry_t;

typedef struct
{
    uint8_t bootloader[440];
    uint32_t signature;
    uint16_t unused;
    partition_table_entry_t primary_partitions[4];
    uint16_t magic_number;
} __attribute__((packed)) master_boot_record_t;

void *mbr_init(device_t *bdev)
{
    if (!bdev || bdev->block_size < sizeof(master_boot_record_t))
    {
        return NULL;
    }

    master_boot_record_t *mbr = kmalloc(sizeof(master_boot_record_t));
    if (!mbr)
    {
        return NULL;
    }

    uint8_t *sector = kmalloc(bdev->block_size);
    if (!sector)
    {
        kfree(mbr);
        return NULL;
    }
    if (device_read_block(0, sector, bdev) < 0)
    {
        kfree(sector);
        kfree(mbr);
        return NULL;
    }
    memcpy(mbr, sector, sizeof(*mbr));
    kfree(sector);

    return (void *)mbr;
}

int mbr_free(device_t *bdev, void *mbr_data)
{
    if (!bdev || !mbr_data)
    {
        return -RES_INVARG;
    }

    kfree(mbr_data);

    return 0;
}

int mbr_test(device_t *bdev)
{
    if (!bdev || bdev->block_size < sizeof(master_boot_record_t))
    {
        return -RES_ETEST;
    }
    uint8_t *sector = kmalloc(bdev->block_size);
    if (!sector)
    {
        return -RES_NOMEM;
    }
    if (device_read_block(0, sector, bdev) < 0)
    {
        kfree(sector);
        return -RES_ETEST;
    }

    uint16_t signature;
    memcpy(&signature, sector + 510, sizeof(signature));
    kfree(sector);
    if (signature != 0xAA55)
    {
        return -RES_ETEST;
    }

    return 0;
}

int mbr_get(uint8_t index, void *mbr_data, virtual_blockdev_t *vbdev)
{
    if (!mbr_data || !vbdev)
    {
        return -RES_INVARG;
    }

    master_boot_record_t *mbr = (master_boot_record_t *)mbr_data;
    if (index >= 4 || mbr->primary_partitions[index].partition_type == 0x00)
    {
        return -RES_EUNKNOWN;
    }

    uint64_t start = mbr->primary_partitions[index].start_lba;
    uint64_t length = mbr->primary_partitions[index].length;
    if (length == 0 || start >= vbdev->bdev->num_blocks ||
        length > vbdev->bdev->num_blocks - start || start > SIZE_MAX || length > SIZE_MAX)
    {
        return -RES_EUNKNOWN;
    }

    vbdev->lba_offset = (size_t)start;
    vbdev->num_blocks = (size_t)length;
    vbdev->type = mbr->primary_partitions[index].partition_type;
    vbdev->index = index;

    return 0;
}
