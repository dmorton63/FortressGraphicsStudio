#include <stdarg.h>

#include "serial.h"
#include "util.h"
#include "io.h"

#define COM1 0x3f8

static int serial_ready;

void serial_init(void)
{
    outb(COM1 + 1, 0x00); /* disable UART interrupts */
    outb(COM1 + 3, 0x80); /* DLAB on */
    outb(COM1 + 0, 0x01); /* divisor 1 = 115200 baud */
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03); /* 8N1, DLAB off */
    outb(COM1 + 2, 0xc7); /* enable and clear FIFOs */
    outb(COM1 + 4, 0x0b);

    /* Loopback self-test; a missing UART reads back 0xff. */
    outb(COM1 + 4, 0x1e);
    outb(COM1 + 0, 0xae);
    if (inb(COM1 + 0) != 0xae) return;
    outb(COM1 + 4, 0x0f);
    serial_ready = 1;
}

static void serial_putc(char c)
{
    if (!serial_ready) return;
    for (int i = 0; i < 100000 && (inb(COM1 + 5) & 0x20) == 0; i++) __asm__ volatile("pause");
    outb(COM1, (uint8_t)c);
}

void serial_write(const char *text)
{
    for (; *text != '\0'; text++) {
        if (*text == '\n') serial_putc('\r');
        serial_putc(*text);
        outb(0xe9, (uint8_t)*text);
    }
}

void klog(const char *fmt, ...)
{
    char line[192];
    va_list args;
    va_start(args, fmt);
    k_vformat(line, sizeof(line), fmt, args);
    va_end(args);
    serial_write(line);
    serial_write("\n");
}

void debug_string(const char *text)
{
    klog("%s", text);
}
