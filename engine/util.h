#ifndef UTIL_H
#define UTIL_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <string.h>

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

#endif
