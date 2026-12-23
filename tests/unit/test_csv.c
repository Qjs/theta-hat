#include "core/csv.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const PeCsvOptions AUTO = {0, false, false};

static PeRawTable read_n(const char *s, size_t n, const PeCsvOptions *o) {
    PeRawTable t;
    PeDiags d;
    pe_diag_clear(&d);
    bool ok = pe_csv_read(s, n, "f.csv", o, &t, &d);
    TEST_ASSERT_TRUE_MESSAGE(ok, d.n ? d.items[0].msg : s);
    return t;
}
static PeRawTable read_ok(const char *s) { return read_n(s, strlen(s), &AUTO); }

static void refuse_n(const char *s, size_t n, const char *fragment, int count) {
    PeRawTable t;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE_MESSAGE(pe_csv_read(s, n, "f.csv", &AUTO, &t, &d), fragment);
    TEST_ASSERT_EQUAL_INT_MESSAGE(count, d.total, d.n ? d.items[0].msg : fragment);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, fragment), d.items[0].msg);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "f.csv"), d.items[0].msg);
    TEST_ASSERT_NOT_NULL_MESSAGE(d.items[0].help, d.items[0].msg);
    TEST_ASSERT_NULL(t.cells);
}
static void refuse(const char *s, const char *fragment) { refuse_n(s, strlen(s), fragment, 1); }

static void test_csv_accepted_forms(void) {
    const char *forms[] = {"x,y\n1,2\n3,4\n",        "x\ty\n1\t2\n3\t4\n",      "x;y\n1;2\n3;4\n",
                           "\xEF\xBB\xBFx,y\n1,2\n3,4", "x,y\r\n1,2\r\n3,4\r\n", "\"x\",\"y\"\n\"1\",2\n 3 ,\"4\"",
                           "\n\nx,y\n\n1,2\n   \n3,4\n\n", "x,y\r1,2\r3,4\r"};
    for (size_t i = 0; i < sizeof forms / sizeof forms[0]; i++) {
        PeRawTable t = read_ok(forms[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(2, t.ncol, forms[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(2, t.nrow, forms[i]);
        TEST_ASSERT_EQUAL_STRING("x", t.names[0]);
        TEST_ASSERT_EQUAL_STRING("y", t.names[1]);
        for (int k = 0; k < 4; k++) {
            TEST_ASSERT_EQUAL_INT(PE_CELL_NUM, t.cells[k].kind);
            TEST_ASSERT_EQUAL_DOUBLE(k + 1, t.cells[k].num);
        }
        pe_raw_free(&t);
    }
}

static void test_csv_quoting_and_lines(void) {
    PeRawTable t = read_ok("x,note\n1,\"a, \"\"b\"\"\nc\"\n2,plain\n");
    TEST_ASSERT_EQUAL_INT(2, t.nrow);
    TEST_ASSERT_EQUAL_STRING("a, \"b\"\nc", t.pool + t.cells[1].text);
    TEST_ASSERT_EQUAL_INT(PE_CELL_TEXT, t.cells[1].kind);
    TEST_ASSERT_EQUAL_INT(2, t.row_line[0]);
    TEST_ASSERT_EQUAL_INT(4, t.row_line[1]);
    pe_raw_free(&t);
}

static void test_csv_refuses_other_files(void) {
    refuse_n("PK\3\4rest", 8, "spreadsheet file", 1);
    refuse_n("PK\3\4rest", 8, "CSV", 1);
    refuse_n("\xD0\xCF\x11\xE0rest", 8, "spreadsheet file", 1);
    refuse_n("\xFF\xFEx\0,\0y\0", 8, "UTF-8", 1);
    refuse_n("x,y\n1,\0", 7, "not a text file", 1);
    refuse("", "empty");
    refuse(" \n\n", "empty");
    refuse("x,y\n", "no data rows");
    refuse("x,y\n,\n", "no data rows");
    refuse("x,y\n1,\"2\n3,4\n", "line 2");
    refuse("x,y,x\n1,2,3\n", "x");
}

static void test_csv_lists_every_uneven_row(void) {
    PeRawTable t;
    PeDiags d;
    pe_diag_clear(&d);
    const char *s = "x,y\n1,2\n1\n1,2,3\n4,5\n";
    TEST_ASSERT_FALSE(pe_csv_read(s, strlen(s), "f.csv", &AUTO, &t, &d));
    TEST_ASSERT_EQUAL_INT(2, d.total);
    TEST_ASSERT_EQUAL_INT(3, d.items[0].line);
    TEST_ASSERT_EQUAL_INT(4, d.items[1].line);
    TEST_ASSERT_NOT_NULL(strstr(d.items[1].msg, "line 4"));
}

static void test_csv_limits(void) {
    size_t cap = 200000, n = 4;
    char *s = malloc(cap);
    strcpy(s, "x,y\n");
    for (int i = 0; i < PE_MAX_ROWS; i++, n += 4) memcpy(s + n, "1,2\n", 4);
    PeRawTable t = read_n(s, n, &AUTO);
    TEST_ASSERT_EQUAL_INT(PE_MAX_ROWS, t.nrow);
    pe_raw_free(&t);
    memcpy(s + n, "1,2\n", 4);
    refuse_n(s, n + 4, "10000", 1);
    free(s);

    char *big = malloc(PE_MAX_FILE + 1);
    memset(big, ' ', PE_MAX_FILE + 1);
    refuse_n(big, PE_MAX_FILE + 1, "8 MB", 1);
    free(big);

    char wide[600] = "";
    for (int i = 0; i < 257; i++) strcat(wide, i ? ",a" : "a");
    refuse(wide, "256");
}

static void test_csv_spreadsheet_leftovers(void) {
    PeRawTable t = read_ok("x,y,,\n1,2,,\n3,4,,\n,,,\n");
    TEST_ASSERT_EQUAL_INT(2, t.ncol);
    TEST_ASSERT_EQUAL_INT(2, t.nrow);
    TEST_ASSERT_EQUAL_INT(2, t.dropped_cols);
    TEST_ASSERT_EQUAL_INT(1, t.dropped_rows);
    pe_raw_free(&t);
    t = read_ok("x,,y\n1,,2\n"); /* an empty column in the middle */
    TEST_ASSERT_EQUAL_INT(2, t.ncol);
    TEST_ASSERT_EQUAL_DOUBLE(2, t.cells[1].num);
    pe_raw_free(&t);
    t = read_ok("x,y\n1,\n,2\n"); /* blanks inside a row are kept */
    TEST_ASSERT_EQUAL_INT(2, t.nrow);
    TEST_ASSERT_EQUAL_INT(PE_CELL_BLANK, t.cells[1].kind);
    TEST_ASSERT_EQUAL_INT(PE_CELL_BLANK, t.cells[2].kind);
    pe_raw_free(&t);
    refuse("x,y\n1,2,3\n", "line 2"); /* data without a name is not dropped */
}

static void test_csv_names(void) {
    PeRawTable t = read_ok("Temp (C),exp,2nd,%%,a b,a-b,Run,caf\xE9 x\n1,2,3,4,5,6,7,8\n");
    const char *want[] = {"Temp_C", "exp_", "c_2nd", "col4", "a_b", "a_b_2", "run", "caf_x"};
    for (int i = 0; i < 8; i++) TEST_ASSERT_EQUAL_STRING(want[i], t.names[i]);
    TEST_ASSERT_EQUAL_STRING("Temp (C)", t.original_names[0]);
    TEST_ASSERT_EQUAL_STRING("caf? x", t.original_names[7]);
    pe_raw_free(&t);
}

static void test_csv_numbers(void) {
    const char *num[] = {"1", "-.5", "+1e3", "  7 "}, *text[] = {"12abc", "0x10", "NaN", "inf", "1e999", "12.3.4", "<", "<a"};
    double v;
    for (int i = 0; i < 4; i++) TEST_ASSERT_EQUAL_INT_MESSAGE(PE_CELL_NUM, pe_cell_parse(num[i], false, &v), num[i]);
    for (int i = 0; i < 8; i++) TEST_ASSERT_EQUAL_INT_MESSAGE(PE_CELL_TEXT, pe_cell_parse(text[i], false, &v), text[i]);
    TEST_ASSERT_EQUAL_INT(PE_CELL_BLANK, pe_cell_parse("  ", false, &v));
    TEST_ASSERT_EQUAL_INT(PE_CELL_BELOW, pe_cell_parse("<1.0", false, &v));
    TEST_ASSERT_EQUAL_DOUBLE(1, v);
    TEST_ASSERT_EQUAL_INT(PE_CELL_ABOVE, pe_cell_parse("> 2", false, &v));
    TEST_ASSERT_EQUAL_DOUBLE(2, v);
}

static void test_csv_decimal_comma(void) {
    const char *s = "x;y\n1,5;2,5\n";
    PeRawTable t = read_ok(s);
    TEST_ASSERT_TRUE(t.has_decimal_commas);
    TEST_ASSERT_EQUAL_INT(';', t.delim);
    TEST_ASSERT_EQUAL_INT(PE_CELL_TEXT, t.cells[0].kind);
    pe_raw_free(&t);
    PeCsvOptions o = {0, true, false};
    t = read_n(s, strlen(s), &o);
    TEST_ASSERT_EQUAL_DOUBLE(1.5, t.cells[0].num);
    TEST_ASSERT_EQUAL_DOUBLE(2.5, t.cells[1].num);
    pe_raw_free(&t);
}

static void test_csv_without_header(void) {
    const char *s = "1,2\n3,4\n";
    PeRawTable t = read_ok(s);
    TEST_ASSERT_TRUE(t.looks_headerless);
    pe_raw_free(&t);
    PeCsvOptions o = {0, false, true};
    t = read_n(s, strlen(s), &o);
    TEST_ASSERT_EQUAL_INT(2, t.nrow);
    TEST_ASSERT_EQUAL_STRING("col1", t.names[0]);
    pe_raw_free(&t);
    t = read_ok("x,y\n1,2\n");
    TEST_ASSERT_FALSE(t.looks_headerless);
    pe_raw_free(&t);
}

static void test_csv_survives_garbage(void) {
    const char *base[] = {"x,y\n1,2\n3,4\n", "x;y\n\"1,5\";2\n", "\xEF\xBB\xBFx\ty\r\n1\t\"a\"\"b\"\r\n", "x,y,,\n1,2,,\n,,,\n"};
    unsigned long long r = 88172645463325252ull;
    for (int i = 0; i < 20000; i++) {
        char s[64];
        const char *b = base[i % 4];
        size_t n = strlen(b);
        memcpy(s, b, n);
        for (int k = 0; k < 1 + i % 4; k++) {
            r ^= r << 13;
            r ^= r >> 7;
            r ^= r << 17;
            s[r % n] = "\",;\t\n\r\0<>x1\xFF."[(r >> 20) % 13];
        }
        if (i % 3 == 0) n = (size_t)(r >> 30) % n;
        PeRawTable t;
        PeDiags d;
        pe_diag_clear(&d);
        PeCsvOptions o = {0, (i & 1) != 0, (i & 2) != 0};
        if (pe_csv_read(s, n, "f.csv", &o, &t, &d)) {
            TEST_ASSERT_TRUE(t.ncol > 0 && t.nrow > 0 && t.ncol <= PE_MAX_COLUMNS);
            for (int c = 0; c < t.ncol; c++) TEST_ASSERT_TRUE(!strcmp(t.names[c], "run") || pe_name_valid(t.names[c]));
        } else {
            TEST_ASSERT_GREATER_THAN_INT(0, d.total);
        }
        pe_raw_free(&t);
    }
}

static void test_csv_refuses_text_after_a_quote(void) {
    refuse("x,y\n\"1\"2,3\n", "line 2");
    refuse("x,y\n\"1\"2,3\n", "after the closing quote");
    PeRawTable t = read_ok("x,y\n\"1\" ,3\n\"\",4\n");
    TEST_ASSERT_EQUAL_INT(PE_CELL_NUM, t.cells[0].kind);
    TEST_ASSERT_EQUAL_INT(PE_CELL_BLANK, t.cells[2].kind);
    pe_raw_free(&t);
    t = read_ok("x;y\n\"1,5\";3\n"); /* only the right separator decides */
    TEST_ASSERT_EQUAL_INT(2, t.ncol);
    pe_raw_free(&t);
}

static void test_csv_never_rounds_to_zero(void) {
    const struct { const char *text; bool number; } cases[] = {{"1e-400", false}, {"-0.001e-330", false}, {"0", true},
                                                               {"0.0", true}, {"0e-400", true}, {"-0", true}, {"5e-324", true}};
    for (int i = 0; i < 7; i++) {
        double v;
        TEST_ASSERT_EQUAL_INT_MESSAGE(cases[i].number ? PE_CELL_NUM : PE_CELL_TEXT, pe_cell_parse(cases[i].text, false, &v), cases[i].text);
    }
}

void suite_csv(void) {
    RUN_TEST(test_csv_accepted_forms);
    RUN_TEST(test_csv_quoting_and_lines);
    RUN_TEST(test_csv_refuses_other_files);
    RUN_TEST(test_csv_lists_every_uneven_row);
    RUN_TEST(test_csv_limits);
    RUN_TEST(test_csv_spreadsheet_leftovers);
    RUN_TEST(test_csv_names);
    RUN_TEST(test_csv_numbers);
    RUN_TEST(test_csv_decimal_comma);
    RUN_TEST(test_csv_without_header);
    RUN_TEST(test_csv_survives_garbage);
    RUN_TEST(test_csv_refuses_text_after_a_quote);
    RUN_TEST(test_csv_never_rounds_to_zero);
}
