/*
 * test.h - a small unit test frame: CHECK records a failure with file and line and goes on.
 */
#ifndef SX_TEST_H
#define SX_TEST_H

#include <stdio.h>

typedef struct
{
    const char *name;
    void (*fn)(void);
} TestCase;

extern int g_test_failures;

#define CHECK(cond)                                                                            \
    do                                                                                         \
    {                                                                                          \
        if (!(cond))                                                                           \
        {                                                                                      \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);                    \
            g_test_failures++;                                                                 \
        }                                                                                      \
    } while (0)

/* Each test file exports one list ending in {NULL, NULL}. */
extern const TestCase console_tests[];
#define CONSOLE_TESTS console_tests

#endif
