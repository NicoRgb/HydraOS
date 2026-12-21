#include <kernel/log.h>
#include <kernel/port.h>
#include <kernel/kprintf.h>
#include <kernel/dbg.h>
#include <kernel/port.h>

#include <stddef.h>
#include <stdarg.h>

#define KLOG_MAX_LENGTH 512
#define VGA_COLS 80
#define VGA_ROWS 25

static volatile uint16_t *const panic_vga = (volatile uint16_t *)0xB8000;

static void panic_e9_write(const char *text)
{
    if (!text)
    {
        return;
    }
    while (*text)
    {
        klog_write_e9(*text++, LOG_LEVEL_ERROR);
    }
}

static uint8_t panic_attr(uint8_t fg, uint8_t bg)
{
    return (uint8_t)((bg << 4) | (fg & 0x0F));
}

static void panic_cell(size_t x, size_t y, char ch, uint8_t attr)
{
    if (x < VGA_COLS && y < VGA_ROWS)
    {
        panic_vga[y * VGA_COLS + x] = ((uint16_t)attr << 8) | (uint8_t)ch;
    }
}

static void panic_fill(size_t x, size_t y, size_t width, size_t height, char ch, uint8_t attr)
{
    for (size_t row = y; row < y + height && row < VGA_ROWS; row++)
    {
        for (size_t col = x; col < x + width && col < VGA_COLS; col++)
        {
            panic_cell(col, row, ch, attr);
        }
    }
}

static size_t panic_text(size_t x, size_t y, size_t width, const char *text, uint8_t attr)
{
    size_t written = 0;
    while (text && *text && written < width && x + written < VGA_COLS)
    {
        if (*text == '\n')
        {
            break;
        }
        panic_cell(x + written, y, *text++, attr);
        written++;
    }
    return written;
}

static void panic_wrapped_text(size_t x, size_t y, size_t width, size_t height,
                               const char *text, uint8_t attr)
{
    size_t row = y;
    size_t col = 0;
    if (!text)
    {
        return;
    }
    while (*text && row < y + height)
    {
        if (*text == '\n')
        {
            text++;
            row++;
            col = 0;
            continue;
        }
        panic_cell(x + col, row, *text++, attr);
        if (++col == width)
        {
            row++;
            col = 0;
        }
    }
    if (*text && row < y + height && width >= 3)
    {
        panic_text(x + width - 3, row, 3, "...", attr);
    }
}

static void panic_box(size_t x, size_t y, size_t width, size_t height, const char *title)
{
    uint8_t border = panic_attr(15, 1);
    for (size_t col = x + 1; col + 1 < x + width; col++)
    {
        panic_cell(col, y, '-', border);
        panic_cell(col, y + height - 1, '-', border);
    }
    for (size_t row = y + 1; row + 1 < y + height; row++)
    {
        panic_cell(x, row, '|', border);
        panic_cell(x + width - 1, row, '|', border);
    }
    panic_cell(x, y, '+', border);
    panic_cell(x + width - 1, y, '+', border);
    panic_cell(x, y + height - 1, '+', border);
    panic_cell(x + width - 1, y + height - 1, '+', border);
    if (title)
    {
        panic_text(x + 2, y, width - 4, title, panic_attr(14, 1));
    }
}

static void panic_screen(const char *file, uint64_t line, const char *message)
{
    uint8_t background = panic_attr(7, 1);
    panic_fill(0, 0, VGA_COLS, VGA_ROWS, ' ', background);
    panic_fill(0, 0, VGA_COLS, 3, ' ', panic_attr(15, 4));
    panic_text(3, 1, 74, "HYDRAOS  /  KERNEL PANIC", panic_attr(15, 4));
    panic_text(57, 1, 20, "SYSTEM HALTED", panic_attr(14, 4));

    panic_box(2, 4, 76, 9, " FAILURE DETAILS ");
    panic_wrapped_text(5, 6, 70, 5, message, panic_attr(15, 1));

    panic_box(2, 14, 76, 6, " SOURCE LOCATION ");
    panic_text(5, 16, 8, "File:", panic_attr(14, 1));
    panic_wrapped_text(12, 16, 62, 1, file, panic_attr(15, 1));
    panic_text(5, 18, 8, "Line:", panic_attr(14, 1));
    char line_text[24];
    snprintf(line_text, sizeof(line_text), "%llu", (unsigned long long)line);
    panic_text(12, 18, 62, line_text, panic_attr(15, 1));

    panic_fill(0, 22, VGA_COLS, 3, ' ', panic_attr(0, 7));
    panic_text(2, 23, 76, "The kernel has halted. See the E9 log for the full diagnostic and stack trace.",
               panic_attr(0, 7));
}

static KRES (*log_write_func)(char c, log_level_t level);

static KRES klog_write_string(const char *str, log_level_t level)
{
    KRES res = RES_SUCCESS;

    for (uint64_t i = 0; str[i] != 0; i++)
    {
        CHECK(log_write_func(str[i], level));
    }

exit:
    return res;
}

KRES klog_write_e9_and_vga(char c, log_level_t level)
{
    KRES res = RES_SUCCESS;

    CHECK(klog_write_e9(c, level));
    CHECK(klog_write_vga(c, level));

exit:
    return res;
}

KRES klog_write_e9(char c, log_level_t level)
{
    (void)level;
    port_byte_out(0xe9, c);
    return RES_SUCCESS;
}

KRES klog_write_null(char c, log_level_t level)
{
    (void)level;
    (void)c;
    return RES_SUCCESS;
}

static size_t col = 0;
static size_t row = 0;
static const size_t NUM_COLS = 80;
static const size_t NUM_ROWS = 25;
static uint16_t *vga_char_mem = (uint16_t *)0xB8000;

static void vga_newline(uint8_t color)
{
    col = 0;
    if (row < NUM_ROWS - 1)
    {
        row++;
        return;
    }

    for (size_t r = 1; r < NUM_ROWS; r++)
    {
        for (size_t c = 0; c < NUM_COLS; c++)
        {
            vga_char_mem[c + (r - 1) * NUM_COLS] = vga_char_mem[c + r * NUM_COLS];
        }
    }

    for (size_t c = 0; c < NUM_COLS; c++)
    {
        vga_char_mem[c + (NUM_ROWS - 1) * NUM_COLS] = (uint16_t)(color << 8);
    }
}

static void vga_backspace(void)
{
    if (col == 0)
    {
        if (row == 0)
        {
            return;
        }
        row--;
        col = NUM_COLS - 1;
        return;
    }

    col--;
}

KRES klog_write_vga(char c, log_level_t level)
{
    KRES res = RES_SUCCESS;
    uint8_t color = 0x00;

    switch (level)
    {
        case LOG_LEVEL_DEBUG:   color = 0x07; break;
        case LOG_LEVEL_INFO:    color = 0x0A; break;
        case LOG_LEVEL_WARNING: color = 0x0E; break;
        case LOG_LEVEL_ERROR:   color = 0x0C; break;
        default:                res = -RES_INVARG; goto exit;
    }

    if (c == '\n')
    {
        vga_newline(color);
        return 0;
    }
    if (c == '\b')
    {
        vga_backspace();
        return 0;
    }
    else if (c == '\t')
    {
        for (uint8_t i = 0; i < 4; i++)
        {
            CHECK(klog_write_vga(' ', level));
        }
        return 0;
    }

    if (col >= NUM_COLS)
    {
        vga_newline(color);
    }

    vga_char_mem[col + row * NUM_COLS] = ((uint16_t)(color << 8)) | c;
    col++;

exit:
    return res;
}

KRES klog_init(KRES (*write_func)(char c, log_level_t level))
{
    if (!write_func)
    {
        return -RES_INVARG;
    }

    log_write_func = write_func;
    return RES_SUCCESS;
}

KRES klog_raw(log_level_t level, const char *fmt, ...)
{
    KRES res = RES_SUCCESS;

    va_list args;
    va_start(args, fmt);
    
    char str[KLOG_MAX_LENGTH];
    vsnprintf(str, KLOG_MAX_LENGTH, fmt, args);

    CHECK(klog_write_string(str, level));

exit:
    va_end(args);
    return res;
}

KRES klog_status(const char *context, int status)
{
    return klog(LOG_LEVEL_ERROR, "%s: %s (%d) - %s",
                context ? context : "operation failed", kstatus_name(status), status,
                kstatus_description(status));
}

KRES klog(log_level_t level, const char *fmt, ...)
{
    KRES res = RES_SUCCESS;

    va_list args;
    va_start(args, fmt);
    
    char str[KLOG_MAX_LENGTH];
    vsnprintf(str, KLOG_MAX_LENGTH, fmt, args);

    switch (level)
    {
    case LOG_LEVEL_DEBUG:
        CHECK(klog_write_string("DEBUG: ", level));
        break;
    case LOG_LEVEL_INFO:
        CHECK(klog_write_string("INFO:  ", level));
        break;
    case LOG_LEVEL_WARNING:
        CHECK(klog_write_string("WARN:  ", level));
        break;
    case LOG_LEVEL_ERROR:
        CHECK(klog_write_string("ERROR: ", level));
        break;
    }

    CHECK(klog_write_string(str, level));
    CHECK(klog_write_string("\n", level));

exit:
    va_end(args);
    return res;
}

void __kpanic(const char *file, uint64_t line, const char *msg, ...)
{
    va_list args;
    va_start(args, msg);
    char str[KLOG_MAX_LENGTH];
    vsnprintf(str, KLOG_MAX_LENGTH, msg, args);
    va_end(args);

    char report[KLOG_MAX_LENGTH];
    snprintf(report, sizeof(report),
             "\n========== HYDRAOS KERNEL PANIC ==========\nSystem halted.\nFile: %s\nLine: %llu\nMessage: %s\nStack trace:\n",
             file ? file : "unknown", (unsigned long long)line, str);
    panic_e9_write(report);
    trace_stack(12, NULL);
    panic_screen(file ? file : "unknown", line, str);

    while (1)
    {
        __asm__ volatile("cli");
        __asm__ volatile("hlt");
    }
}

void __kpanic_minimal(const char *msg)
{
    const char *message = msg ? msg : "fatal kernel error";
    panic_e9_write("\n========== HYDRAOS KERNEL PANIC ==========\nSystem halted.\nMessage: ");
    panic_e9_write(message);
    panic_e9_write("\nStack trace unavailable (minimal panic path).\n");
    panic_screen("unavailable", 0, message);
    while (1)
    {
        __asm__ volatile("cli");
        __asm__ volatile("hlt");
    }
}

void __kpanic_status(const char *file, uint64_t line, const char *context, int status)
{
    __kpanic(file, line, "%s: %s (%d) - %s",
             context ? context : "operation failed", kstatus_name(status), status,
             kstatus_description(status));
}
