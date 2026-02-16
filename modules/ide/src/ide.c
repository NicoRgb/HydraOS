#include <ide.h>
#include <kernel/port.h>
#include <kernel/kmm.h>
#include <kernel/dev/pci.h>
#include <kernel/pit.h>
#include <kernel/string.h>
#include <kernel/isr.h>
#include <stdbool.h>
#include <stdint.h>

/*
 WARNING:
 This driver has breaking bugs and should not be used until fixed
*/

/*
 * Legacy IDE (ATA/ATAPI) PIO driver
 *
 * TODO:
 *  - DMA (Bus Master IDE)
 *  - ATAPI write / eject
 */

#define IDE_POLL_TIMEOUT 1000000

/* Status */
#define ATA_SR_BSY   0x80
#define ATA_SR_DRDY  0x40
#define ATA_SR_DF    0x20
#define ATA_SR_DRQ   0x08
#define ATA_SR_ERR   0x01

/* Commands */
#define ATA_CMD_READ_PIO        0x20
#define ATA_CMD_READ_PIO_EXT    0x24
#define ATA_CMD_WRITE_PIO       0x30
#define ATA_CMD_WRITE_PIO_EXT   0x34
#define ATA_CMD_CACHE_FLUSH     0xE7
#define ATA_CMD_CACHE_FLUSH_EXT 0xEA
#define ATA_CMD_PACKET         0xA0
#define ATA_CMD_IDENTIFY        0xEC
#define ATA_CMD_IDENTIFY_PACKET 0xA1

#define ATAPI_CMD_READ 0xA8

/* Channels */
#define ATA_PRIMARY   0
#define ATA_SECONDARY 1

/* Directions */
#define ATA_READ  0
#define ATA_WRITE 1

/* Registers */
#define ATA_REG_DATA       0x00
#define ATA_REG_ERROR      0x01
#define ATA_REG_FEATURES   0x01
#define ATA_REG_SECCOUNT0  0x02
#define ATA_REG_LBA0       0x03
#define ATA_REG_LBA1       0x04
#define ATA_REG_LBA2       0x05
#define ATA_REG_HDDEVSEL   0x06
#define ATA_REG_COMMAND    0x07
#define ATA_REG_STATUS     0x07
#define ATA_REG_SECCOUNT1  0x08
#define ATA_REG_LBA3       0x09
#define ATA_REG_LBA4       0x0A
#define ATA_REG_LBA5       0x0B
#define ATA_REG_CONTROL    0x0C
#define ATA_REG_ALTSTATUS  0x0C

/* IDENTIFY offsets */
#define ATA_IDENT_HEADS        6
#define ATA_IDENT_SECTORS      12
#define ATA_IDENT_MODEL        54
#define ATA_IDENT_CAPABILITIES 98
#define ATA_IDENT_COMMANDSETS  164
#define ATA_IDENT_MAX_LBA      120
#define ATA_IDENT_MAX_LBA_EXT  200

#define IDE_ATA   0
#define IDE_ATAPI 1

typedef struct {
    uint16_t base;
    uint16_t ctrl;
    uint16_t bmide;
    uint8_t  nIEN;
} ide_channel_registers_t;

typedef struct {
    uint8_t  reserved;
    uint8_t  channel;
    uint8_t  drive;
    uint16_t type;
    uint16_t capabilities;
    uint32_t command_sets;
    uint32_t size;
    uint8_t  model[41];
} ide_device_t;

/* Globals */
static ide_channel_registers_t channels[2];
static ide_device_t ide_devices[4];
static uint8_t ide_buf[2048];

static volatile uint8_t ide_irq_invoked = 0;

/* -------------------------------------------------- */

static inline void ide_400ns_delay(uint8_t ch)
{
    for (int i = 0; i < 4; i++)
        port_byte_in(channels[ch].ctrl);
}

static void ide_write(uint8_t ch, uint8_t reg, uint8_t data)
{
    if (reg < 0x08)
        port_byte_out(channels[ch].base + reg, data);
    else if (reg < 0x0C)
        port_byte_out(channels[ch].base + reg - 6, data);
    else
        port_byte_out(channels[ch].ctrl + reg - 0x0A, data);
}

static uint8_t ide_read(uint8_t ch, uint8_t reg)
{
    if (reg < 0x08)
        return port_byte_in(channels[ch].base + reg);
    else if (reg < 0x0C)
        return port_byte_in(channels[ch].base + reg - 6);
    return port_byte_in(channels[ch].ctrl + reg - 0x0A);
}

static uint8_t ide_poll(uint8_t ch, bool check)
{
    ide_400ns_delay(ch);

    for (uint32_t i = 0; i < IDE_POLL_TIMEOUT; i++) {
        uint8_t st = ide_read(ch, ATA_REG_STATUS);
        if (!(st & ATA_SR_BSY)) {
            if (check) {
                if (st & ATA_SR_ERR) return 2;
                if (st & ATA_SR_DF)  return 1;
                if (!(st & ATA_SR_DRQ)) return 3;
            }
            return 0;
        }
    }
    return 4; /* timeout */
}

/* -------------------------------------------------- */
/* IRQ */

void ide_irq(interrupt_frame_t *frame)
{
    (void)frame;
    ide_irq_invoked = 1;

    /* Acknowledge */
    ide_read(ATA_PRIMARY, ATA_REG_STATUS);
    ide_read(ATA_SECONDARY, ATA_REG_STATUS);
}

/* -------------------------------------------------- */
/* ATA access */

uint32_t simple_checksum(const void *data, size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t sum = 0;

    for (size_t i = 0; i < len; i++)
    {
        sum ^= (uint32_t)bytes[i] << ((i % 4) * 8);
    }

    return sum;
}

static uint8_t ide_ata_access(
    uint8_t direction,
    uint8_t drive,
    uint64_t lba,
    uint8_t count,
    const uint8_t *buf_in,
    uint8_t *buf_out)
{
    ide_device_t *dev = &ide_devices[drive];
    uint8_t ch = dev->channel;
    uint8_t slave = dev->drive;

    uint8_t lba_io[6] = {0};
    uint8_t lba_mode;
    uint8_t head = 0;

    if (lba >= (1ULL << 28)) {
        /* LBA48 */
        lba_mode = 2;
        for (int i = 0; i < 6; i++)
            lba_io[i] = (lba >> (i * 8)) & 0xFF;
    } else {
        /* LBA28 */
        lba_mode = 1;
        lba_io[0] = (lba >> 0)  & 0xFF;
        lba_io[1] = (lba >> 8)  & 0xFF;
        lba_io[2] = (lba >> 16) & 0xFF;
        head = (lba >> 24) & 0x0F;
    }

    ide_irq_invoked = 0;
    ide_write(ch, ATA_REG_CONTROL, 0); /* enable IRQs */

    ide_write(ch, ATA_REG_HDDEVSEL, 0xE0 | (slave << 4) | head);
    ide_400ns_delay(ch);

    if (lba_mode == 2) {
        ide_write(ch, ATA_REG_SECCOUNT1, 0);
        ide_write(ch, ATA_REG_LBA3, lba_io[3]);
        ide_write(ch, ATA_REG_LBA4, lba_io[4]);
        ide_write(ch, ATA_REG_LBA5, lba_io[5]);
    }

    ide_write(ch, ATA_REG_SECCOUNT0, count);
    ide_write(ch, ATA_REG_LBA0, lba_io[0]);
    ide_write(ch, ATA_REG_LBA1, lba_io[1]);
    ide_write(ch, ATA_REG_LBA2, lba_io[2]);

    uint8_t cmd =
        (direction == ATA_READ)
            ? (lba_mode == 2 ? ATA_CMD_READ_PIO_EXT : ATA_CMD_READ_PIO)
            : (lba_mode == 2 ? ATA_CMD_WRITE_PIO_EXT : ATA_CMD_WRITE_PIO);

    ide_write(ch, ATA_REG_COMMAND, cmd);

    for (uint8_t s = 0; s < count; s++) {
        if (ide_poll(ch, true))
            return 1;

        for (int i = 0; i < 256; i++) {
            if (direction == ATA_READ) {
                uint16_t w = port_word_in(channels[ch].base);
                memcpy(buf_out, &w, 2);
                buf_out += 2;
            } else {
                uint16_t w;
                memcpy(&w, buf_in, 2);
                port_word_out(channels[ch].base, w);
                buf_in += 2;
            }
        }
    }

    if (direction == ATA_WRITE) {
        ide_write(ch, ATA_REG_COMMAND,
            lba_mode == 2 ? ATA_CMD_CACHE_FLUSH_EXT : ATA_CMD_CACHE_FLUSH);
        ide_poll(ch, false);
    }

    return 0;
}

/* -------------------------------------------------- */
/* Initialization */

static void ide_initialize(
    uint32_t p_base,
    uint32_t p_ctrl,
    uint32_t s_base,
    uint32_t s_ctrl)
{
    channels[ATA_PRIMARY].base = (p_base & 0xFFFFFFFC) ?: 0x1F0;
    channels[ATA_PRIMARY].ctrl = (p_ctrl & 0xFFFFFFFC) ?: 0x3F6;
    channels[ATA_SECONDARY].base = (s_base & 0xFFFFFFFC) ?: 0x170;
    channels[ATA_SECONDARY].ctrl = (s_ctrl & 0xFFFFFFFC) ?: 0x376;

    ide_write(ATA_PRIMARY, ATA_REG_CONTROL, 2);
    ide_write(ATA_SECONDARY, ATA_REG_CONTROL, 2);

    uint8_t count = 0;

    for (uint8_t ch = 0; ch < 2; ch++) {
        for (uint8_t dr = 0; dr < 2; dr++) {
            ide_devices[count].reserved = 0;

            ide_write(ch, ATA_REG_HDDEVSEL, 0xA0 | (dr << 4));
            ide_400ns_delay(ch);
            ide_write(ch, ATA_REG_COMMAND, ATA_CMD_IDENTIFY);
            ide_400ns_delay(ch);

            if (ide_read(ch, ATA_REG_STATUS) == 0)
                continue;

            if (ide_poll(ch, true))
                continue;

            for (int i = 0; i < 256; i++)
                ((uint16_t *)ide_buf)[i] = port_word_in(channels[ch].base);

            ide_device_t *dev = &ide_devices[count];
            dev->reserved = 1;
            dev->channel = ch;
            dev->drive = dr;
            dev->type = IDE_ATA;
            dev->capabilities =
                *(uint16_t *)(ide_buf + ATA_IDENT_CAPABILITIES);
            dev->command_sets =
                *(uint32_t *)(ide_buf + ATA_IDENT_COMMANDSETS);

            if (dev->command_sets & (1 << 26))
                dev->size = *(uint32_t *)(ide_buf + ATA_IDENT_MAX_LBA_EXT);
            else
                dev->size = *(uint32_t *)(ide_buf + ATA_IDENT_MAX_LBA);

            for (int i = 0; i < 40; i += 2) {
                dev->model[i]     = ide_buf[ATA_IDENT_MODEL + i + 1];
                dev->model[i + 1] = ide_buf[ATA_IDENT_MODEL + i];
            }
            dev->model[40] = 0;

            count++;
        }
    }
}

/* -------------------------------------------------- */
/* Block device API */

#define MAX_TRACKED_LBAS 262144   // 128 MB worth of sectors (262k * 512)
static uint8_t lba_first_byte[MAX_TRACKED_LBAS];
static bool lba_seen[MAX_TRACKED_LBAS];

int ide_read_block(uint64_t lba, uint8_t *data, device_t *bdev)
{
    if (bdev->checksum != simple_checksum(bdev, sizeof(device_t) - sizeof(uint32_t)))
    {
        PANIC("bdev got corrupted");
    }

    ide_device_t *dev = &ide_devices[(uintptr_t)bdev->driver_data];

    memset(data, 0xCC, 512);

    int rc = -ide_ata_access(ATA_READ,
                             (uintptr_t)bdev->driver_data,
                             lba,
                             1,
                             NULL,
                             data);

    if (rc != 0)
        return rc;

    /* ----------------- VERIFICATION ----------------- */

    if (lba < MAX_TRACKED_LBAS)
    {
        uint8_t b = data[0];

        if (!lba_seen[lba])
        {
            lba_seen[lba] = true;
            lba_first_byte[lba] = b;
        }
        else
        {
            if (lba_first_byte[lba] != b)
            {
                LOG_ERROR(
                    "LBA %llu changed: old=%02x new=%02x",
                    lba,
                    lba_first_byte[lba],
                    b
                );
                PANIC("validation failure read block");
            }
        }
    }

    if (data[0] == 0xCC)
    {
        PANIC("ide read block canary failed");
    }

    return rc;
}

int ide_write_block(uint64_t lba, const uint8_t *data, device_t *bdev)
{
    ide_device_t *dev = &ide_devices[(uintptr_t)bdev->driver_data];
    return -ide_ata_access(ATA_WRITE,
                           (uintptr_t)bdev->driver_data,
                           lba, 1, data, NULL);
}

int ide_eject(device_t *bdev)
{
    if (!bdev)
    {
        return -RES_INVARG;
    }
    if (ide_devices[(uint64_t)bdev->driver_data].type != IDE_ATAPI)
    {
        return -RES_EUNKNOWN;
    }

    // TODO

    return 0;
}

int ide_free(device_t *bdev)
{
    if (!bdev)
    {
        return -RES_INVARG;
    }

    kfree(bdev);

    return 0;
}

#define PROG_IF_PRIMARY_NATIVE_MODE 0b00000001
#define PROG_IF_SECONDARY_NATIVE_MODE 0b00000100
#define PROG_IF_DMA_SUPPORT 0b10000000

static bool ide_initialized = false;

extern driver_t ide_driver;
device_ops_t ide_ops = {
    .free = &ide_free,
    .read_block = &ide_read_block,
    .write_block = &ide_write_block,
    .eject = &ide_eject,
};

device_t *ide_create(size_t index, pci_device_t *pci_dev)
{
    if (index >= 4)
    {
        return NULL;
    }

    if (!ide_initialized)
    {
        if (register_interrupt_handler(14, &ide_irq) < 0)
        {
            return NULL;
        }

        if (register_interrupt_handler(15, &ide_irq) < 0)
        {
            return NULL;
        }

        uint32_t primary_base = 0x1f0;
        uint32_t primary_control_base = 0x3f6;
        uint32_t secondary_base = 0x170;
        uint32_t secondary_control_base = 0x376;

        if ((pci_dev->prog_if & PROG_IF_PRIMARY_NATIVE_MODE) == PROG_IF_PRIMARY_NATIVE_MODE)
        {
            primary_base = pci_dev->bars[0].address;
            primary_control_base = pci_dev->bars[1].address;
        }
        if ((pci_dev->prog_if & PROG_IF_SECONDARY_NATIVE_MODE) == PROG_IF_SECONDARY_NATIVE_MODE)
        {
            secondary_base = pci_dev->bars[2].address;
            secondary_control_base = pci_dev->bars[3].address;
        }

        ide_initialize(primary_base, primary_control_base, secondary_base, secondary_control_base);
        ide_initialized = true;
    }

    ide_device_t *dev = &ide_devices[index];

    if (dev->size == 0)
    {
        return NULL;
    }

    device_t *bdev = kmalloc(sizeof(device_t));
    if (!bdev)
    {
        return NULL;
    }

    bdev->type = DEVICE_BLOCK;
    bdev->driver = &ide_driver;
    bdev->ops = &ide_ops;
    bdev->pci_dev = pci_dev;
    bdev->block_size = dev->type == IDE_ATA ? 512 : 2048;
    bdev->num_blocks = dev->size;
    bdev->driver_data = (void *)index;
    strncpy(bdev->model, (char *)dev->model, BLOCKDEV_MODEL_MAX_LEN);
    bdev->blockdev_type = BLOCKDEV_TYPE_HARD_DRIVE;
    if (dev->type == IDE_ATAPI)
    {
        bdev->blockdev_type = BLOCKDEV_TYPE_REMOVABLE;
    }
    bdev->available = true;

    bdev->checksum = simple_checksum(bdev, sizeof(device_t) - sizeof(uint32_t));

    return bdev;
}
