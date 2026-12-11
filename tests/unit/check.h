/* check.h - a few assertion macros; each test is a function registered in main.c. */
#ifndef CHECK_H
#define CHECK_H
#include <stdio.h>

extern int check_failures;
#define CHECK(cond) do { if (!(cond)) { check_failures++; \
    fprintf(stderr, "  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); if (_a != _b) { check_failures++; \
    fprintf(stderr, "  %s:%d: %s == %s failed: %lld != %lld\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)
#endif
