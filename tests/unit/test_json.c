#include "engine/json.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void test_json_every_kind_of_value(void) {
    PeJson j = {0};
    pe_json_open(&j, NULL, '{');
    pe_json_str(&j, "s", "a\"b\\c\n\x01");
    pe_json_str(&j, "u", "\xC2\xB5m");
    pe_json_str(&j, "none", NULL);
    pe_json_int(&j, "i", -3);
    pe_json_bool(&j, "t", true);
    pe_json_bool(&j, "f", false);
    pe_json_num(&j, "half", 0.5);
    pe_json_num(&j, "nan", NAN);
    pe_json_num(&j, "inf", -INFINITY);
    pe_json_open(&j, "list", '[');
    pe_json_num(&j, NULL, 1);
    pe_json_open(&j, NULL, '{');
    pe_json_close(&j, '}');
    pe_json_str(&j, NULL, "");
    pe_json_close(&j, ']');
    pe_json_open(&j, "empty", '[');
    pe_json_close(&j, ']');
    pe_json_close(&j, '}');
    TEST_ASSERT_FALSE(j.failed);
    TEST_ASSERT_EQUAL_STRING("{\"s\":\"a\\\"b\\\\c\\n\\u0001\",\"u\":\"\xC2\xB5m\",\"none\":null,\"i\":-3,\"t\":true,\"f\":false,"
                             "\"half\":0.5,\"nan\":null,\"inf\":null,\"list\":[1,{},\"\"],\"empty\":[]}",
                             j.s);
    TEST_ASSERT_EQUAL_size_t(strlen(j.s), j.n);
    free(j.s);
}

static void test_json_numbers_read_back_exactly(void) {
    const f64 values[] = {0.1, 1.0 / 3, 5e-324, 1.7976931348623157e308, -2.5e-7, 123456789012345680.0, 0};
    for (int i = 0; i < 7; i++) {
        PeJson j = {0};
        pe_json_num(&j, NULL, values[i]);
        TEST_ASSERT_TRUE_MESSAGE(strtod(j.s, NULL) == values[i], j.s);
        free(j.s);
    }
}

static void test_json_stays_failed(void) {
    PeJson j = {0};
    pe_json_str(&j, NULL, "kept");
    j.failed = true;
    pe_json_open(&j, "more", '{');
    pe_json_int(&j, "n", 1);
    pe_json_close(&j, '}');
    TEST_ASSERT_EQUAL_STRING("\"kept\"", j.s);
    free(j.s);
}

void suite_json(void) {
    RUN_TEST(test_json_every_kind_of_value);
    RUN_TEST(test_json_numbers_read_back_exactly);
    RUN_TEST(test_json_stays_failed);
}
