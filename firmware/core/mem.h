/* mem.h - memset/memcpy, from the C library when there is one, declared here when there is not. */
#ifndef SYSTOLE_MEM_H
#define SYSTOLE_MEM_H
#include <stddef.h>
#if __STDC_HOSTED__
#include <string.h>
#else
void *memset(void *dst, int c, size_t n);
void *memcpy(void *restrict dst, const void *restrict src, size_t n);
#endif
#endif
