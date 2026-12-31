/* Minimal host test helper: include in exactly one .c file per test program. */
#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>

#include "p10.h"

static int failures;
static int asserts_hit;

void p10_assert_failed(const char *file, int line) {
    (void)file;
    (void)line;
    asserts_hit++;
}

static void check(bool ok, int line) {
    if (!ok) {
        (void)printf("FAIL line %d\n", line);
        failures++;
    }
}
#define CHECK(e) check((e), __LINE__)

static int check_result(void) {
    (void)printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}

#endif
