// A tiny test runner. A test is a function; RUN calls it; CHECK reports what
// failed and carries on. main returns TEST_RESULT().
#ifndef TEST_H
#define TEST_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int test_checks, test_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        test_checks++;                                                       \
        if (!(cond)) {                                                       \
            test_failures++;                                                 \
            printf("FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, __func__, #cond); \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        long long test_a = (long long)(a), test_b = (long long)(b);          \
        test_checks++;                                                       \
        if (test_a != test_b) {                                              \
            test_failures++;                                                 \
            printf("FAIL %s:%d (%s): %s is %lld, expected %lld\n", __FILE__, \
                   __LINE__, __func__, #a, test_a, test_b);                  \
        }                                                                    \
    } while (0)

#define RUN(test) do { test(); printf("ran %s\n", #test); } while (0)

#define TEST_RESULT()                                                        \
    (printf("%d checks, %d failed\n", test_checks, test_failures),           \
     test_failures || !test_checks ? EXIT_FAILURE : EXIT_SUCCESS)

// The same "random" numbers every run, so a failure can be repeated.
static uint32_t test_seed = 0x12345678;
static inline uint32_t test_random(void) {
    test_seed ^= test_seed << 13;
    test_seed ^= test_seed >> 17;
    test_seed ^= test_seed << 5;
    return test_seed;
}

// A copy in a block of exactly len bytes, so that the address sanitizer
// catches a read even one byte past the end. The caller frees it.
static inline uint8_t *test_exact_copy(const uint8_t *buf, size_t len) {
    uint8_t *p = malloc(len ? len : 1);
    if (len) memcpy(p, buf, len);
    return p;
}

#endif
