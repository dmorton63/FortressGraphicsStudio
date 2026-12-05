#ifndef UTIL_H
#define UTIL_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

void *memset(void *dest, int value, size_t count);
void *memcpy(void *dest, const void *src, size_t count);
void *memmove(void *dest, const void *src, size_t count);
int memcmp(const void *a, const void *b, size_t count);

size_t k_strlen(const char *s);
int k_streq(const char *a, const char *b);
int k_startswith(const char *s, const char *prefix);
void k_strcpy(char *dest, const char *src, size_t size);
char k_tolower(char c);
const char *k_skip_spaces(const char *s);
int k_parse_int(const char *s, int *out);

/* Minimal snprintf: supports %s, %d, %u, %x (min 2 digits), %c and %%. */
int k_format(char *buf, size_t size, const char *fmt, ...);
int k_vformat(char *buf, size_t size, const char *fmt, va_list args);

void outb(uint16_t port, uint8_t value);
uint8_t inb(uint16_t port);

static inline void outw(uint16_t port, uint16_t value)
{
    __asm__ volatile("outw %0, %1" :: "a"(value), "Nd"(port));
}

void debug_string(const char *text);

#endif
