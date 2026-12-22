#include <kernel/proc/stream.h>
#include <kernel/kmm.h>
#include <kernel/string.h>
#include <kernel/kprintf.h>
#include <kernel/fs/vfs.h>

#define TTY_CANONICAL 1U
#define TTY_ECHO 2U
#define TTY_BUFFER_SIZE 256U
typedef struct tty_state
{
    device_t *input, *output;
    uint32_t refs, mode;
    uint8_t input_buffer[TTY_BUFFER_SIZE];
    size_t input_count, input_read;
    uint8_t escape[16];
    size_t escape_count;
    bool in_escape;
    chardev_color_t foreground, background;
} tty_state_t;
static tty_state_t console_tty;
static bool console_tty_initialized;

stream_t *stream_create_tty(device_t *input, device_t *output, mount_node_t *mount)
{
    if (!input || input->type != DEVICE_INPUT || !output || output->type != DEVICE_CHAR) return NULL;
    if (!console_tty_initialized)
    {
        memset(&console_tty, 0, sizeof(console_tty));
        console_tty.input = input;
        console_tty.output = output;
        console_tty.mode = TTY_CANONICAL | TTY_ECHO;
        console_tty.foreground = CHARDEV_COLOR_WHITE;
        console_tty.background = CHARDEV_COLOR_BLACK;
        console_tty_initialized = true;
    }
    stream_t *stream = kmalloc(sizeof(*stream));
    if (!stream) return NULL;
    memset(stream, 0, sizeof(*stream));
    stream->type = STREAM_TYPE_TTY;
    stream->mount = mount;
    stream->tty = &console_tty;
    console_tty.refs++;
    return stream;
}

int tty_set_mode(stream_t *stream, uint32_t mode)
{
    if (!stream || stream->type != STREAM_TYPE_TTY || (mode & ~3U)) return -RES_INVARG;
    stream->tty->mode = mode;
    return RES_SUCCESS;
}

static chardev_color_t tty_ansi_color(unsigned value, bool background)
{
    static const chardev_color_t colors[8] = {CHARDEV_COLOR_BLACK, CHARDEV_COLOR_RED, CHARDEV_COLOR_GREEN, CHARDEV_COLOR_BROWN, CHARDEV_COLOR_BLUE, CHARDEV_COLOR_MAGENTA, CHARDEV_COLOR_CYAN, CHARDEV_COLOR_LIGHT_GRAY};
    if (value == 0) return background ? CHARDEV_COLOR_BLACK : CHARDEV_COLOR_WHITE;
    if (value >= 30 && value <= 37) return colors[value - 30];
    if (value >= 40 && value <= 47) return colors[value - 40];
    if (value >= 90 && value <= 97) return (chardev_color_t)(colors[value - 90] + 8);
    if (value >= 100 && value <= 107) return (chardev_color_t)(colors[value - 100] + 8);
    return background ? CHARDEV_COLOR_BLACK : CHARDEV_COLOR_WHITE;
}

static int tty_output_char(tty_state_t *tty, char c)
{
    if (tty->in_escape || c == '\033')
    {
        if (!tty->in_escape) { tty->in_escape = true; tty->escape_count = 0; return 0; }
        if (tty->escape_count < sizeof(tty->escape)) tty->escape[tty->escape_count++] = c;
        if (tty->escape_count > 1 && c >= '@' && c <= '~')
        {
            if (c == 'm')
            {
                unsigned value = 0;
                for (size_t i = 1; i < tty->escape_count; i++)
                {
                    char x = (char)tty->escape[i];
                    if (x >= '0' && x <= '9') value = value * 10 + (unsigned)(x - '0');
                    else if (x == ';' || x == 'm') { if (value == 0) { tty->foreground = CHARDEV_COLOR_WHITE; tty->background = CHARDEV_COLOR_BLACK; } else if (value >= 30 && value <= 107) { if (value < 40 || (value >= 90 && value < 100)) tty->foreground = tty_ansi_color(value, false); else tty->background = tty_ansi_color(value, true); } value = 0; }
                }
            }
            tty->in_escape = false;
        }
        return 0;
    }
    return device_write(c, tty->foreground, tty->background, tty->output);
}

stream_t *stream_create_bidirectional(uint8_t flags)
{
    stream_t *stream = kmalloc(sizeof(stream_t));
    if (!stream)
    {
        return NULL;
    }

    memset(stream, 0, sizeof(stream_t));

    stream->type = STREAM_TYPE_BIDIRECTIONAL;
    stream->flags = flags;

    stream->buffer = kmalloc(sizeof(shared_ring_buffer_t));
    if (!stream->buffer)
    {
        kfree(stream);
        return NULL;
    }

    stream->buffer->buffer = pmm_alloc();
    if (!stream->buffer->buffer)
    {
        kfree(stream->buffer);
        kfree(stream);
        return NULL;
    }
    
    stream->buffer->max_size = PAGE_SIZE;
    stream->buffer->read_offset = 0;
    stream->buffer->write_offset = 0;
    stream->buffer->refcount = 1;
    stream->mount = NULL;

    return stream;
}

stream_t *stream_create_file(struct _file_node *node, mount_node_t *mount)
{
    stream_t *stream = kmalloc(sizeof(stream_t));
    if (!stream)
    {
        return NULL;
    }

    memset(stream, 0, sizeof(stream_t));

    stream->type = STREAM_TYPE_FILE;
    stream->node = node;
    stream->mount = mount;

    return stream;
}

stream_t *stream_create_driver(uint8_t flags, device_t *device, mount_node_t *mount)
{
    stream_t *stream = kmalloc(sizeof(stream_t));
    if (!stream)
    {
        return NULL;
    }

    memset(stream, 0, sizeof(stream_t));

    stream->type = STREAM_TYPE_DRIVER;
    stream->flags = flags;
    stream->mount = mount;

    stream->device = device;

    return stream;
}

void stream_free(stream_t *stream)
{
    if (!stream)
    {
        return;
    }
    switch (stream->type)
    {
    case STREAM_TYPE_BIDIRECTIONAL:
        stream->buffer->refcount -= 1;
        if (stream->buffer->refcount <= 0)
        {
            pmm_free((uint64_t *)stream->buffer->buffer);
            kfree(stream->buffer);
        }
        break;
    case STREAM_TYPE_FILE:
        vfs_close(stream);
        break;
    case STREAM_TYPE_DRIVER:
        break;
    case STREAM_TYPE_TTY:
        if (stream->tty && stream->tty->refs) stream->tty->refs--;
        break;
    default:
        PANIC("invalid stream type");
        break;
    }
    kfree(stream);
}

int stream_read(stream_t *stream, uint8_t *data, size_t size, size_t *bytes_read)
{
    if (!stream || !data || !bytes_read)
    {
        return -RES_INVARG;
    }

    memset(data, 0, size);

    *bytes_read = 0;
    switch (stream->type)
    {
    case STREAM_TYPE_BIDIRECTIONAL:
        for (size_t i = 0; i < size && stream->buffer->read_offset != stream->buffer->write_offset; i++)
        {
            data[i] = stream->buffer->buffer[stream->buffer->read_offset];
            stream->buffer->read_offset = (stream->buffer->read_offset + 1) % stream->buffer->max_size;
            (*bytes_read)++;
        }
        break;
    case STREAM_TYPE_FILE:
        if (!stream->node)
        {
            return -RES_INVARG;
        }
        if (stream->node->offset >= stream->node->filesize)
        {
            break;
        }
        *bytes_read = size;
        if (*bytes_read > stream->node->filesize - stream->node->offset)
        {
            *bytes_read = stream->node->filesize - stream->node->offset;
        }
        int res = vfs_read(stream, *bytes_read, data);
        if (res < 0)
        {
            return -RES_EUNKNOWN;
        }

        break;
    case STREAM_TYPE_DRIVER:
        switch (stream->device->type)
        {
        case DEVICE_INPUT:
            inputpacket_t packet;
            size_t i = 0;
            while (device_poll(&packet, stream->device) == 0 && packet.type != IPACKET_NULL && i < size)
            {
                if (packet.type != IPACKET_KEYDOWN && packet.type != IPACKET_KEYREPEAT)
                {
                    continue;
                }
                data[i++] = inputdev_packet_to_ascii(&packet);
                (*bytes_read)++;
            }

            break;
        case DEVICE_BLOCK:
            // TODO: implement
            break;
        case DEVICE_CHAR:
            return -RES_EUNKNOWN;
        default:
            return -RES_INVARG;
        }
        break;
    case STREAM_TYPE_TTY:
    {
        tty_state_t *tty = stream->tty;
        size_t written = 0;
        bool canonical = (tty->mode & TTY_CANONICAL) != 0;
        if (tty->input_read == tty->input_count)
        {
            tty->input_read = tty->input_count = 0;
        }

        bool line_ready = false;
        if (canonical)
            for (size_t i = tty->input_read; i < tty->input_count; i++)
                if (tty->input_buffer[i] == '\n') { line_ready = true; break; }

        while (!line_ready && tty->input_count < TTY_BUFFER_SIZE)
        {
            inputpacket_t packet;
            if (device_poll(&packet, tty->input) < 0 || packet.type == IPACKET_NULL) break;
            if (packet.type != IPACKET_KEYDOWN && packet.type != IPACKET_KEYREPEAT) continue;
            char ch = inputdev_packet_to_ascii(&packet);
            if (!ch) continue;
            if (ch == '\b' || ch == 0x7f)
            {
                if (tty->input_count > tty->input_read)
                {
                    tty->input_count--;
                    if (tty->mode & TTY_ECHO) { tty_output_char(tty, '\b'); tty_output_char(tty, ' '); tty_output_char(tty, '\b'); }
                }
                continue;
            }
            tty->input_buffer[tty->input_count++] = ch;
            if (tty->mode & TTY_ECHO) tty_output_char(tty, ch);
            if (canonical && ch == '\n') line_ready = true;
        }
        if (canonical && !line_ready) break;
        while (written < size && tty->input_read < tty->input_count)
            data[written++] = tty->input_buffer[tty->input_read++];
        *bytes_read = written;
        break;
    }
    default:
        return -RES_INVARG;
    }

    return 0;
}

int stream_write(stream_t *stream, const uint8_t *data, size_t size, size_t *bytes_written)
{
    if (!stream || !data || !bytes_written)
    {
        return -RES_INVARG;
    }

    *bytes_written = 0;
    switch (stream->type)
    {
    case STREAM_TYPE_BIDIRECTIONAL:
        for (size_t i = 0; i < size; i++)
        {
            stream->buffer->buffer[stream->buffer->write_offset] = data[i];
            stream->buffer->write_offset = (stream->buffer->write_offset + 1) % stream->buffer->max_size;
            (*bytes_written)++;
        }
        
        // TODO: this is a suboptimal way to do this as it will leave artifacts after an overflow
        if (stream->buffer->write_offset == stream->buffer->read_offset && *bytes_written > 0)
        {
            stream->buffer->buffer[stream->buffer->write_offset] = 0;
            stream->buffer->write_offset = (stream->buffer->write_offset + 1) % stream->buffer->max_size;
        }
        break;
    case STREAM_TYPE_FILE:
        *bytes_written = size;
        int res = vfs_write(stream, size, data);
        if (res < 0)
        {
            return -RES_EUNKNOWN;
        }

        break;
    case STREAM_TYPE_DRIVER:
        switch (stream->device->type)
        {
        case DEVICE_CHAR:
            for (size_t i = 0; i < size; i++)
            {
                int res = device_write((char)data[i], CHARDEV_COLOR_WHITE, CHARDEV_COLOR_BLACK, stream->device);
                if (res < 0)
                {
                    return res;
                }

                (*bytes_written)++;
            }

            break;
        case DEVICE_BLOCK:
            // TODO: implement
            break;

        case DEVICE_INPUT:
            return -RES_EUNKNOWN;
        default:
            return -RES_INVARG;
        }
        break;
    case STREAM_TYPE_TTY:
        for (size_t i = 0; i < size; i++)
        {
            int status = tty_output_char(stream->tty, (char)data[i]);
            if (status < 0) return status;
            (*bytes_written)++;
        }
        break;
    default:
        return -RES_INVARG;
    }

    return 0;
}

int stream_flush(stream_t *stream)
{
    if (stream->type == STREAM_TYPE_BIDIRECTIONAL)
    {
        stream->buffer->read_offset = stream->buffer->write_offset;
    }

    return 0;
}

stream_t *stream_clone(stream_t *src)
{
    if (!src)
    {
        return NULL;
    }

    switch(src->type)
    {
    case STREAM_TYPE_BIDIRECTIONAL:
    {
        stream_t *dest = kmalloc(sizeof(stream_t));
        if (!dest)
        {
            return NULL;
        }

        memset(dest, 0, sizeof(stream_t));

        dest->type = src->type;
        dest->flags = src->flags;
        dest->buffer = src->buffer;
        dest->buffer->refcount += 1;
        dest->buffer->max_size = src->buffer->max_size;
        dest->buffer->read_offset = src->buffer->read_offset;
        dest->buffer->write_offset = src->buffer->write_offset;

        return dest;
    }
    case STREAM_TYPE_FILE:
    {
        if (!src->node)
        {
            return NULL;
        }
        struct _file_node *node = kmalloc(sizeof(*node));
        if (!node)
        {
            return NULL;
        }
        memcpy(node, src->node, sizeof(*node));
        stream_t *dest = stream_create_file(node, src->mount);
        if (!dest)
        {
            kfree(node);
        }
        return dest;
    }
    case STREAM_TYPE_DRIVER:
        return stream_create_driver(src->flags, src->device, src->mount);
    case STREAM_TYPE_TTY:
    {
        stream_t *dest = kmalloc(sizeof(*dest));
        if (!dest) return NULL;
        memcpy(dest, src, sizeof(*dest));
        dest->tty->refs++;
        return dest;
    }
    default:
        return NULL;
    }
}
