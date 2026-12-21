#include <ide.h>
#include <kernel/port.h>
#include <kernel/kmm.h>
#include <kernel/dev/pci.h>
#include <kernel/string.h>

#define ATA_PRIMARY 0
#define ATA_SECONDARY 1
#define ATA_READ 0
#define ATA_WRITE 1

#define ATA_STATUS_ERR 0x01
#define ATA_STATUS_DRQ 0x08
#define ATA_STATUS_DF 0x20
#define ATA_STATUS_BSY 0x80

#define ATA_CMD_READ_PIO 0x20
#define ATA_CMD_READ_PIO_EXT 0x24
#define ATA_CMD_WRITE_PIO 0x30
#define ATA_CMD_WRITE_PIO_EXT 0x34
#define ATA_CMD_CACHE_FLUSH 0xE7
#define ATA_CMD_CACHE_FLUSH_EXT 0xEA
#define ATA_CMD_IDENTIFY 0xEC

#define IDE_POLL_TIMEOUT 1000000U

typedef struct
{
    uint16_t base;
    uint16_t control;
} ide_channel_t;

typedef struct
{
    bool present;
    bool lba48;
    uint8_t channel;
    uint8_t drive;
    uint64_t sectors;
    char model[BLOCKDEV_MODEL_MAX_LEN];
} ide_device_t;

static ide_channel_t channels[2];
static ide_device_t ide_devices[4];
static bool ide_initialized;

static void ata_delay(uint8_t channel)
{
    for (unsigned i = 0; i < 4; i++)
    {
        (void)port_byte_in(channels[channel].control);
    }
}

static void ata_select(uint8_t channel, uint8_t drive, uint8_t head)
{
    port_byte_out(channels[channel].base + 6, (uint8_t)(0xA0 | (drive << 4) | head));
    ata_delay(channel);
}

static int ata_wait(uint8_t channel, bool require_data)
{
    ata_delay(channel);
    for (uint32_t i = 0; i < IDE_POLL_TIMEOUT; i++)
    {
        uint8_t status = port_byte_in(channels[channel].base + 7);
        if (status == 0 || status == 0xFF)
        {
            return -RES_UNAVAILABLE;
        }
        if (status & ATA_STATUS_BSY)
        {
            continue;
        }
        if (status & (ATA_STATUS_ERR | ATA_STATUS_DF))
        {
            return -RES_EUNKNOWN;
        }
        if (!require_data || (status & ATA_STATUS_DRQ))
        {
            return 0;
        }
    }
    return -RES_TIMEOUT;
}

static void ata_copy_model(ide_device_t *device, const uint16_t *identify)
{
    const uint8_t *raw = (const uint8_t *)&identify[27];
    for (size_t i = 0; i < 40; i += 2)
    {
        device->model[i] = (char)raw[i + 1];
        device->model[i + 1] = (char)raw[i];
    }
    device->model[40] = '\0';
    for (size_t i = 40; i > 0 && device->model[i - 1] == ' '; i--)
    {
        device->model[i - 1] = '\0';
    }
}

static bool ata_identify(uint8_t channel, uint8_t drive, ide_device_t *device)
{
    uint16_t identify[256];
    ata_select(channel, drive, 0);
    port_byte_out(channels[channel].control, 0x02); // Polling mode, interrupts masked.
    port_byte_out(channels[channel].base + 2, 0);
    port_byte_out(channels[channel].base + 3, 0);
    port_byte_out(channels[channel].base + 4, 0);
    port_byte_out(channels[channel].base + 5, 0);
    port_byte_out(channels[channel].base + 7, ATA_CMD_IDENTIFY);

    uint8_t status = port_byte_in(channels[channel].base + 7);
    if (status == 0 || status == 0xFF)
    {
        return false;
    }

    int rc = ata_wait(channel, true);
    if (rc < 0)
    {
        // This driver only exposes ATA disks; leave ATAPI devices untouched.
        return false;
    }

    for (size_t i = 0; i < 256; i++)
    {
        identify[i] = port_word_in(channels[channel].base);
    }

    if ((identify[49] & (1U << 9)) == 0)
    {
        return false;
    }

    device->channel = channel;
    device->drive = drive;
    device->lba48 = (identify[83] & (1U << 10)) != 0;
    if (device->lba48)
    {
        device->sectors = (uint64_t)identify[100] |
                          ((uint64_t)identify[101] << 16) |
                          ((uint64_t)identify[102] << 32) |
                          ((uint64_t)identify[103] << 48);
    }
    else
    {
        device->sectors = (uint64_t)identify[60] | ((uint64_t)identify[61] << 16);
    }
    ata_copy_model(device, identify);
    device->present = device->sectors != 0;
    return device->present;
}

static void ide_initialize(uint32_t primary_base, uint32_t primary_control,
                           uint32_t secondary_base, uint32_t secondary_control)
{
    channels[ATA_PRIMARY].base = (uint16_t)(primary_base & 0xFFFC);
    channels[ATA_PRIMARY].control = (uint16_t)((primary_control & 0xFFFC) + 2);
    channels[ATA_SECONDARY].base = (uint16_t)(secondary_base & 0xFFFC);
    channels[ATA_SECONDARY].control = (uint16_t)((secondary_control & 0xFFFC) + 2);

    for (uint8_t channel = 0; channel < 2; channel++)
    {
        for (uint8_t drive = 0; drive < 2; drive++)
        {
            uint8_t index = channel * 2 + drive;
            memset(&ide_devices[index], 0, sizeof(ide_devices[index]));
            (void)ata_identify(channel, drive, &ide_devices[index]);
        }
    }
}

static int ide_ata_access(uint8_t index, uint8_t direction, uint64_t lba, uint8_t *buffer)
{
    if (index >= 4 || !buffer || !ide_devices[index].present)
    {
        return -RES_INVARG;
    }

    ide_device_t *device = &ide_devices[index];
    if (lba >= device->sectors || (!device->lba48 && lba >= (1ULL << 28)))
    {
        return -RES_INVARG;
    }

    uint8_t channel = device->channel;
    bool use_lba48 = device->lba48 && lba >= (1ULL << 28);
    ata_select(channel, device->drive, use_lba48 ? 0x40 : (uint8_t)(0x40 | ((lba >> 24) & 0x0F)));

    if (use_lba48)
    {
        port_byte_out(channels[channel].base + 2, 0); // high-order sector count (one sector)
        port_byte_out(channels[channel].base + 3, (uint8_t)(lba >> 24));
        port_byte_out(channels[channel].base + 4, (uint8_t)(lba >> 32));
        port_byte_out(channels[channel].base + 5, (uint8_t)(lba >> 40));
    }
    port_byte_out(channels[channel].base + 2, 1);
    port_byte_out(channels[channel].base + 3, (uint8_t)lba);
    port_byte_out(channels[channel].base + 4, (uint8_t)(lba >> 8));
    port_byte_out(channels[channel].base + 5, (uint8_t)(lba >> 16));
    port_byte_out(channels[channel].base + 7,
                  direction == ATA_READ
                      ? (use_lba48 ? ATA_CMD_READ_PIO_EXT : ATA_CMD_READ_PIO)
                      : (use_lba48 ? ATA_CMD_WRITE_PIO_EXT : ATA_CMD_WRITE_PIO));

    int status = ata_wait(channel, true);
    if (status < 0)
    {
        return status;
    }

    for (size_t i = 0; i < 256; i++)
    {
        if (direction == ATA_READ)
        {
            uint16_t word = port_word_in(channels[channel].base);
            memcpy(buffer + i * 2, &word, sizeof(word));
        }
        else
        {
            uint16_t word;
            memcpy(&word, buffer + i * 2, sizeof(word));
            port_word_out(channels[channel].base, word);
        }
    }

    if (direction == ATA_WRITE)
    {
        port_byte_out(channels[channel].base + 7,
                      use_lba48 ? ATA_CMD_CACHE_FLUSH_EXT : ATA_CMD_CACHE_FLUSH);
        status = ata_wait(channel, false);
    }
    return status;
}

static int ide_read_block(uint64_t lba, uint8_t *data, device_t *bdev)
{
    if (!bdev || !data || (uintptr_t)bdev->driver_data >= 4 || bdev->block_size != 512)
    {
        return -RES_INVARG;
    }
    return ide_ata_access((uint8_t)(uintptr_t)bdev->driver_data, ATA_READ, lba, data);
}

static int ide_write_block(uint64_t lba, const uint8_t *data, device_t *bdev)
{
    if (!bdev || !data || (uintptr_t)bdev->driver_data >= 4 || bdev->block_size != 512)
    {
        return -RES_INVARG;
    }
    return ide_ata_access((uint8_t)(uintptr_t)bdev->driver_data, ATA_WRITE, lba, (uint8_t *)data);
}

static int ide_eject(device_t *bdev)
{
    (void)bdev;
    return -RES_UNAVAILABLE;
}

static int ide_free(device_t *bdev)
{
    if (!bdev)
    {
        return -RES_INVARG;
    }
    kfree(bdev);
    return 0;
}

#define PROG_IF_PRIMARY_NATIVE_MODE 0x01
#define PROG_IF_SECONDARY_NATIVE_MODE 0x04

extern driver_t ide_driver;
static device_ops_t ide_ops = {
    .free = &ide_free,
    .read_block = &ide_read_block,
    .write_block = &ide_write_block,
    .eject = &ide_eject,
};

device_t *ide_create(size_t index, pci_device_t *pci_dev)
{
    if (index >= 4 || !pci_dev)
    {
        return NULL;
    }

    if (!ide_initialized)
    {
        pci_enable_device(pci_dev);
        uint32_t primary_base = 0x1F0;
        uint32_t primary_control = 0x3F4;
        uint32_t secondary_base = 0x170;
        uint32_t secondary_control = 0x374;

        if (pci_dev->prog_if & PROG_IF_PRIMARY_NATIVE_MODE)
        {
            if (pci_dev->bars[0].type != BAR_TYPE_INPUT_OUTPUT ||
                pci_dev->bars[1].type != BAR_TYPE_INPUT_OUTPUT)
            {
                return NULL;
            }
            primary_base = pci_dev->bars[0].address;
            primary_control = pci_dev->bars[1].address;
        }
        if (pci_dev->prog_if & PROG_IF_SECONDARY_NATIVE_MODE)
        {
            if (pci_dev->bars[2].type != BAR_TYPE_INPUT_OUTPUT ||
                pci_dev->bars[3].type != BAR_TYPE_INPUT_OUTPUT)
            {
                return NULL;
            }
            secondary_base = pci_dev->bars[2].address;
            secondary_control = pci_dev->bars[3].address;
        }

        ide_initialize(primary_base, primary_control, secondary_base, secondary_control);
        ide_initialized = true;
    }

    ide_device_t *device = &ide_devices[index];
    if (!device->present || device->sectors > SIZE_MAX)
    {
        return NULL;
    }

    device_t *bdev = kmalloc(sizeof(device_t));
    if (!bdev)
    {
        return NULL;
    }
    memset(bdev, 0, sizeof(*bdev));
    bdev->type = DEVICE_BLOCK;
    bdev->driver = &ide_driver;
    bdev->ops = &ide_ops;
    bdev->pci_dev = pci_dev;
    bdev->block_size = 512;
    bdev->num_blocks = (size_t)device->sectors;
    bdev->driver_data = (void *)(uintptr_t)index;
    strncpy(bdev->model, device->model, sizeof(bdev->model) - 1);
    bdev->blockdev_type = BLOCKDEV_TYPE_HARD_DRIVE;
    bdev->available = true;
    return bdev;
}
