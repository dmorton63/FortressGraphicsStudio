#ifndef FORTRESS_IO_H
#define FORTRESS_IO_H

#include <stdint.h>

void outb(uint16_t port, uint8_t value);
uint8_t inb(uint16_t port);

static inline void outw(uint16_t port, uint16_t value)
{
    __asm__ volatile("outw %0, %1" :: "a"(value), "Nd"(port));
}

/* Logs a short boot milestone. */
void debug_string(const char *text);

#endif
