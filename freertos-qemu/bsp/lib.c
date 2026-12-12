/* SPDX-License-Identifier: MIT
 * Freestanding libc subset (-fno-builtin -nostdlib): the kernel and the real
 * reassembler call memcpy/memset; provide them plus a few helpers.
 */
#include <stddef.h>

void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *dd = d; const unsigned char *ss = s;
    while (n--) *dd++ = *ss++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *dd = d; const unsigned char *ss = s;
    if (dd < ss) { while (n--) *dd++ = *ss++; }
    else { dd += n; ss += n; while (n--) *--dd = *--ss; }
    return d;
}

void *memset(void *d, int c, size_t n)
{
    unsigned char *dd = d;
    while (n--) *dd++ = (unsigned char)c;
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *aa = a, *bb = b;
    while (n--) { if (*aa != *bb) return (int)*aa - (int)*bb; aa++; bb++; }
    return 0;
}

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

char *strncpy(char *d, const char *s, size_t n)
{
    char *dd = d;
    while (n && (*dd++ = *s++)) n--;
    while (n--) *dd++ = '\0';
    return d;
}
