#include <stdarg.h>

#include "util.h"
#include "serial.h"

void *memset(void *dest, int value, size_t count)
{
    void *d = dest;
    __asm__ volatile("rep stosb"
                     : "+D"(d), "+c"(count)
                     : "a"(value)
                     : "memory");
    return dest;
}

void *memcpy(void *dest, const void *src, size_t count)
{
    void *d = dest;
    __asm__ volatile("rep movsb"
                     : "+D"(d), "+S"(src), "+c"(count)
                     :
                     : "memory");
    return dest;
}

void *memmove(void *dest, const void *src, size_t count)
{
    unsigned char *d = dest;
    const unsigned char *s = src;
    if (d == s || count == 0) {
        return dest;
    }
    if (d < s || d >= s + count) {
        return memcpy(dest, src, count);
    }
    while (count-- > 0) {
        d[count] = s[count];
    }
    return dest;
}

int memcmp(const void *a, const void *b, size_t count)
{
    const unsigned char *x = a;
    const unsigned char *y = b;
    for (size_t i = 0; i < count; i++) {
        if (x[i] != y[i]) {
            return x[i] < y[i] ? -1 : 1;
        }
    }
    return 0;
}

size_t k_strlen(const char *s)
{
    size_t n = 0;
    while (s[n] != '\0') n++;
    return n;
}

int k_streq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

int k_startswith(const char *s, const char *prefix)
{
    while (*prefix != '\0') {
        if (*s++ != *prefix++) return 0;
    }
    return 1;
}

void k_strcpy(char *dest, const char *src, size_t size)
{
    if (size == 0) return;
    size_t i = 0;
    for (; i + 1 < size && src[i] != '\0'; i++) {
        dest[i] = src[i];
    }
    dest[i] = '\0';
}

char k_tolower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

const char *k_skip_spaces(const char *s)
{
    while (*s == ' ') s++;
    return s;
}

int k_parse_int(const char *s, int *out)
{
    int sign = 1;
    int value = 0;
    int digits = 0;
    s = k_skip_spaces(s);
    if (*s == '-' || *s == '+') {
        if (*s == '-') sign = -1;
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        if (value < 100000000) value = value * 10 + (*s - '0');
        s++;
        digits++;
    }
    if (digits == 0) return 0;
    *out = value * sign;
    return 1;
}

static void emit(char *buf, size_t size, size_t *pos, char c)
{
    if (*pos + 1 < size) buf[*pos] = c;
    (*pos)++;
}

static void emit_unsigned(char *buf, size_t size, size_t *pos, uint64_t value)
{
    char digits[24];
    int n = 0;
    do {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value != 0);
    while (n > 0) emit(buf, size, pos, digits[--n]);
}

int k_vformat(char *buf, size_t size, const char *fmt, va_list args)
{
    size_t pos = 0;
    for (; *fmt != '\0'; fmt++) {
        if (*fmt != '%') {
            emit(buf, size, &pos, *fmt);
            continue;
        }
        fmt++;
        if (*fmt == '\0') break;
        switch (*fmt) {
        case 's': {
            const char *s = va_arg(args, const char *);
            if (s == NULL) s = "(null)";
            while (*s != '\0') emit(buf, size, &pos, *s++);
            break;
        }
        case 'd': {
            int v = va_arg(args, int);
            if (v < 0) {
                emit(buf, size, &pos, '-');
                emit_unsigned(buf, size, &pos, (uint64_t)(-(int64_t)v));
            } else {
                emit_unsigned(buf, size, &pos, (uint64_t)v);
            }
            break;
        }
        case 'x': {
            unsigned int v = va_arg(args, unsigned int);
            char hex[8];
            int n = 0;
            do {
                hex[n++] = "0123456789abcdef"[v & 15];
                v >>= 4;
            } while (v != 0);
            if (n == 1) hex[n++] = '0';
            while (n > 0) emit(buf, size, &pos, hex[--n]);
            break;
        }
        case 'u':
            emit_unsigned(buf, size, &pos, va_arg(args, unsigned int));
            break;
        case 'c':
            emit(buf, size, &pos, (char)va_arg(args, int));
            break;
        default:
            emit(buf, size, &pos, *fmt);
            break;
        }
    }
    if (size > 0) buf[pos < size ? pos : size - 1] = '\0';
    return (int)pos;
}

int k_format(char *buf, size_t size, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int n = k_vformat(buf, size, fmt, args);
    va_end(args);
    return n;
}

void debug_string(const char *text)
{
    klog("%s", text);
}
