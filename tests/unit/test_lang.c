#include "core/lang.h"
#include "core/number.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static f64 value(const char *expr) {
    char src[4096];
    snprintf(src, sizeof src, "y = %s", expr);
    PeProgram p;
    PeDiags d;
    pe_diag_clear(&d);
    bool ok = pe_parse(src, strlen(src), &p, &d);
    TEST_ASSERT_TRUE_MESSAGE(ok, d.n ? d.items[0].msg : expr);
    f64 v = NAN;
    int bad;
    TEST_ASSERT_TRUE_MESSAGE(pe_direct_eval(&p, p.st[0].node, NULL, &v, &bad), expr);
    pe_program_free(&p);
    return v;
}

static void error(const char *src, int line, int col, const char *fragment) {
    PeProgram p;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE_MESSAGE(pe_parse(src, strlen(src), &p, &d), src);
    pe_program_free(&p);
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, d.n, src);
    TEST_ASSERT_EQUAL_INT_MESSAGE(line, d.items[0].line, src);
    TEST_ASSERT_EQUAL_INT_MESSAGE(col, d.items[0].col, src);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, fragment), d.items[0].msg);
}

static void test_lang_precedence(void) {
    TEST_ASSERT_EQUAL_DOUBLE(-4, value("-2^2"));
    TEST_ASSERT_EQUAL_DOUBLE(512, value("2^3^2"));
    TEST_ASSERT_EQUAL_DOUBLE(0.25, value("2^-2"));
    TEST_ASSERT_EQUAL_DOUBLE(7, value("1 + 2*3"));
    TEST_ASSERT_EQUAL_DOUBLE(1, value("8/4/2"));
    TEST_ASSERT_EQUAL_DOUBLE(-6, value("2*-3"));
    TEST_ASSERT_DOUBLE_WITHIN(1e-15, 1, value("log(exp(1))"));
    TEST_ASSERT_DOUBLE_WITHIN(1e-15, 3, value("log10(1000)"));
    TEST_ASSERT_EQUAL_DOUBLE(5, value("if(1 < 2, 5, log(-1))"));
    TEST_ASSERT_EQUAL_DOUBLE(7, value("if(2 <= 1, log(-1), 7)"));
    TEST_ASSERT_EQUAL_DOUBLE(3, value("max(min(5, 3), abs(-2))"));
    TEST_ASSERT_EQUAL_DOUBLE(2, value("sqrt(4) # a comment"));
}

static void test_lang_errors_have_positions(void) {
    error("y = a*(x + b", 1, 7, "unclosed");
    error("y = a + * x", 1, 9, "expected a value");
    error("a = 1\ny = foo(x)", 2, 5, "unknown function foo");
    error("y = normal(m, s)", 1, 5, "normal is an objective, not a function");
    error("y = exp(a, b)", 1, 5, "exp takes 1 argument");
    error("y = max(a)", 1, 5, "max takes 2 arguments");
    error("d(C)/dt = -k*C", 1, 1, "not supported yet");
    error("init C = 2", 1, 1, "not supported yet");
    error("loglik = 2", 1, 1, "not supported yet");
    error("objective poisson", 1, 11, "not supported yet");
    error("objective best", 1, 11, "unknown objective");
    error("y = 2 < 3", 1, 7, "only inside if");
    error("fixed k = a", 1, 11, "must be a number");
    error("y = 2 x", 1, 7, "2*x");
    error("y = a)", 1, 6, "unexpected )");
    error("y =", 1, 4, "expected a value");
    error("y", 1, 2, "expected =");
    error("exp = 2", 1, 1, "reserved");
    error("fixed pi = 3", 1, 7, "pi is built in");
    error("y = 2pi", 1, 6, "2*pi");
    error("y = if(a, 1, 2)", 1, 8, "comparison");
}

static void test_lang_reports_every_bad_line(void) {
    const char *src = "a = (1\nb = 2\nc = *3\n";
    PeProgram p;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE(pe_parse(src, strlen(src), &p, &d));
    pe_program_free(&p);
    TEST_ASSERT_EQUAL_INT(2, d.total);
    TEST_ASSERT_EQUAL_INT(1, d.items[0].line);
    TEST_ASSERT_EQUAL_INT(3, d.items[1].line);
}

static void test_lang_statements(void) {
    const char *src = "# header\r\n\r\ny = A*x\r\nfixed c = -2*3\nper_run A, B\nobjective least_squares weights w";
    PeProgram p;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE(pe_parse(src, strlen(src), &p, &d));
    TEST_ASSERT_EQUAL_INT(5, p.nst);
    TEST_ASSERT_EQUAL_INT(PE_ST_EQUATION, p.st[0].kind);
    TEST_ASSERT_EQUAL_INT(3, p.st[0].line);
    TEST_ASSERT_EQUAL_STRING("y", p.names[p.st[0].name]);
    TEST_ASSERT_EQUAL_INT(PE_ST_FIXED, p.st[1].kind);
    TEST_ASSERT_EQUAL_INT(PE_ST_PER_RUN, p.st[2].kind);
    TEST_ASSERT_EQUAL_STRING("B", p.names[p.st[3].name]);
    TEST_ASSERT_EQUAL_INT(PE_ST_OBJECTIVE, p.st[4].kind);
    TEST_ASSERT_EQUAL_STRING("w", p.names[p.st[4].weight_name]);
    pe_program_free(&p);
}

static bool nested_ok(int depth) {
    char src[1024] = "y = ";
    size_t n = 4;
    for (int i = 0; i < depth; i++) src[n++] = '(';
    src[n++] = '1';
    for (int i = 0; i < depth; i++) src[n++] = ')';
    PeProgram p;
    PeDiags d;
    pe_diag_clear(&d);
    bool ok = pe_parse(src, n, &p, &d);
    if (!ok) TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "nested too deeply"), d.items[0].msg);
    pe_program_free(&p);
    return ok;
}

static void test_lang_limits(void) {
    TEST_ASSERT_TRUE(nested_ok(128));
    TEST_ASSERT_FALSE(nested_ok(129));

    static char big[PE_MAX_SOURCE + 2];
    PeProgram p;
    PeDiags d;
    memset(big, ' ', sizeof big);
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE(pe_parse(big, PE_MAX_SOURCE + 1, &p, &d));
    pe_program_free(&p);

    /* 1+1+... has 2n-1 nodes: 2048 terms fit in 4096 nodes, 2049 do not. */
    for (int terms = 2048; terms <= 2049; terms++) {
        size_t n = 0;
        n += (size_t)sprintf(big, "y = 1");
        for (int i = 1; i < terms; i++) {
            big[n++] = '+';
            big[n++] = '1';
        }
        pe_diag_clear(&d);
        bool ok = pe_parse(big, n, &p, &d);
        TEST_ASSERT_EQUAL_INT(terms == 2048, ok);
        if (ok) {
            f64 v;
            int bad;
            TEST_ASSERT_TRUE(pe_direct_eval(&p, p.st[0].node, NULL, &v, &bad));
            TEST_ASSERT_EQUAL_DOUBLE(2048, v);
        }
        pe_program_free(&p);
    }

    pe_diag_clear(&d);
    TEST_ASSERT_FALSE(pe_parse("y = 1\0+2", 8, &p, &d));
    pe_program_free(&p);

    char longname[80] = "";
    memset(longname, 'a', 64);
    strcpy(longname + 64, " = 1");
    error(longname, 1, 1, "too long");
}

static void test_lang_eval_names_the_failing_operation(void) {
    const struct { const char *src; int col; } cases[] = {
        {"y = 1 + log(-1)", 9}, {"y = 2*sqrt(-1)", 7}, {"y = 1/0", 6}, {"y = (-2)^0.5", 9}};
    for (int i = 0; i < ARRAY_LEN(cases); i++) {
        PeProgram p;
        PeDiags d;
        pe_diag_clear(&d);
        TEST_ASSERT_TRUE(pe_parse(cases[i].src, strlen(cases[i].src), &p, &d));
        f64 v;
        int bad = -1;
        TEST_ASSERT_FALSE_MESSAGE(pe_direct_eval(&p, p.st[0].node, NULL, &v, &bad), cases[i].src);
        TEST_ASSERT_EQUAL_INT_MESSAGE(cases[i].col, p.nodes[bad].col, cases[i].src);
        pe_program_free(&p);
    }
}

static void test_lang_numbers(void) {
    TEST_ASSERT_EQUAL_DOUBLE(0.5, value(".5"));
    TEST_ASSERT_EQUAL_DOUBLE(0.001, value("1e-3"));
    TEST_ASSERT_EQUAL_DOUBLE(2, value("2."));
    error("y = 0x10", 1, 6, "0*x10");
    error("y = 1e999", 1, 5, "too large");

    f64 v = 0;
    TEST_ASSERT_TRUE(pe_parse_number(" -.5 ", 5, false, &v));
    TEST_ASSERT_EQUAL_DOUBLE(-0.5, v);
    TEST_ASSERT_TRUE(pe_parse_number("+1e3", 4, false, &v));
    TEST_ASSERT_EQUAL_DOUBLE(1000, v);
    TEST_ASSERT_TRUE(pe_parse_number("1,5", 3, true, &v));
    TEST_ASSERT_EQUAL_DOUBLE(1.5, v);
    const char *bad[] = {"", " ", "12abc", "0x10", "NaN", "inf", "1e999", "12.3.4", "1,5", ".", "e5", "--1", "1 2"};
    for (int i = 0; i < ARRAY_LEN(bad); i++)
        TEST_ASSERT_FALSE_MESSAGE(pe_parse_number(bad[i], strlen(bad[i]), false, &v), bad[i]);
}

static void test_lang_pi_is_a_number(void) {
    const char *src = "y = 2*pi*x\nfixed c = pi/2";
    PeProgram p;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE_MESSAGE(pe_parse(src, strlen(src), &p, &d), d.n ? d.items[0].msg : "");
    for (int i = 0; i < p.nname; i++) TEST_ASSERT_TRUE(strcmp(p.names[i], "pi") != 0);
    f64 c;
    int bad;
    TEST_ASSERT_TRUE(pe_direct_eval(&p, p.st[1].node, NULL, &c, &bad));
    TEST_ASSERT_DOUBLE_WITHIN(1e-15, 1.5707963267948966, c);
    pe_program_free(&p);
}

static void test_lang_name_rules(void) {
    TEST_ASSERT_TRUE(pe_name_valid("k_2"));
    const char *bad[] = {"", "2k", "_k", "a b", "exp", "fixed", "per_run", "run", "pi", "k-1"};
    for (int i = 0; i < ARRAY_LEN(bad); i++) TEST_ASSERT_FALSE_MESSAGE(pe_name_valid(bad[i]), bad[i]);
}

static void test_lang_refuses_numbers_too_small_to_store(void) {
    PeProgram p;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE(pe_parse("y = 1e-400*x", 12, &p, &d));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "too small"), d.items[0].msg);
    pe_program_free(&p);
}

void suite_lang(void) {
    RUN_TEST(test_lang_precedence);
    RUN_TEST(test_lang_errors_have_positions);
    RUN_TEST(test_lang_reports_every_bad_line);
    RUN_TEST(test_lang_statements);
    RUN_TEST(test_lang_limits);
    RUN_TEST(test_lang_eval_names_the_failing_operation);
    RUN_TEST(test_lang_numbers);
    RUN_TEST(test_lang_pi_is_a_number);
    RUN_TEST(test_lang_name_rules);
    RUN_TEST(test_lang_refuses_numbers_too_small_to_store);
}
