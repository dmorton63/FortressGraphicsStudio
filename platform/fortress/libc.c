/* Freestanding libc pieces the kernel needs (GCC may emit calls to these). */
#include <string.h>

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
