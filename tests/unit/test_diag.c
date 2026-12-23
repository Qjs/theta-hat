#include "core/diag.h"
#include "suites.h"
#include "unity.h"
#include <string.h>

static void test_diag_counts_past_capacity(void) {
    PeDiags d;
    pe_diag_clear(&d);
    for (int i = 0; i < 25; i++) pe_diag_add(&d, i + 7, 1, 1, "problem %d", i);
    TEST_ASSERT_EQUAL_INT(20, d.n);
    TEST_ASSERT_EQUAL_INT(25, d.total);
    TEST_ASSERT_EQUAL_INT(7, d.items[0].line);
    TEST_ASSERT_EQUAL_STRING("problem 0", d.items[0].msg);
}

static void test_diag_truncates_long_message(void) {
    char text[501];
    memset(text, 'x', 500);
    text[500] = 0;
    PeDiags d;
    pe_diag_clear(&d);
    pe_diag_add(&d, 0, 0, 0, "%s", text);
    TEST_ASSERT_EQUAL_size_t(sizeof d.items[0].msg - 1, strlen(d.items[0].msg));
}

void suite_diag(void) {
    RUN_TEST(test_diag_counts_past_capacity);
    RUN_TEST(test_diag_truncates_long_message);
}
