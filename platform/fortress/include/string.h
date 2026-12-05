#ifndef FORTRESS_STRING_H
#define FORTRESS_STRING_H

/* Minimal <string.h> for the freestanding kernel build (see libc.c). */
#include <stddef.h>

void *memset(void *dest, int value, size_t count);
void *memcpy(void *dest, const void *src, size_t count);
void *memmove(void *dest, const void *src, size_t count);
int memcmp(const void *a, const void *b, size_t count);

#endif
