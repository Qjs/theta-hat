#include "core/math.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <stdio.h>
#include <string.h>

/* Every character is half an em wide, so positions can be worked out by hand. */
static f32 half_em(void *user, PeMathFont font, f32 size, const char *text) {
    (void)user, (void)font;
    int n = 0;
    for (; *text; text++) n += ((u8)*text & 0xC0) != 0x80;
    return (f32)n * size / 2;
}
static const PeMathMeasure MEASURE = {half_em, NULL};

static PeProgram prog;
static PeMath math;
static char dump[4096];

/* Lay out the first line of a model. The dump lists what is drawn in order, with / for a line. */
static bool lay(const char *src, const char *by, const char (*values)[PE_NAME_CAP]) {
    PeDiags d;
    pe_diag_clear(&d);
    pe_math_free(&math);
    pe_program_free(&prog);
    TEST_ASSERT_TRUE_MESSAGE(pe_parse(src, strlen(src), &prog, &d), src);
    const bool ok = pe_math_equation(&math, &MEASURE, 20, prog.names[prog.st[0].name], by, &prog, prog.st[0].node, values);
    size_t n = 0;
    dump[0] = 0;
    for (int i = 0; i < math.n && n < sizeof dump - PE_NAME_CAP; i++)
        n += (size_t)snprintf(dump + n, sizeof dump - n, "%s", math.items[i].rule ? "/" : math.items[i].text);
    return ok;
}
static void shows(const char *want, const char *src) {
    TEST_ASSERT_TRUE_MESSAGE(lay(src, NULL, NULL), src);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want, dump, src);
    for (int i = 0; i < math.n; i++) { /* nothing sticks out of the size reported */
        const PeMathItem *t = &math.items[i];
        TEST_ASSERT_TRUE_MESSAGE(t->x >= -0.01f && t->x + t->w <= math.w + 0.01f, src);
        TEST_ASSERT_TRUE_MESSAGE(t->y >= -math.up && t->y <= math.down, src);
    }
}
static const PeMathItem *item(const char *text) {
    for (int i = 0; i < math.n; i++)
        if (text ? !math.items[i].rule && !strcmp(math.items[i].text, text) : math.items[i].rule) return &math.items[i];
    TEST_FAIL_MESSAGE(text ? text : "no line");
    return NULL;
}

static void test_math_fraction(void) {
    shows("y=a+b/c", "y = (a + b)/c");
    const PeMathItem *line = item(NULL);
    TEST_ASSERT_TRUE(item("a")->y < line->y && line->y < item("c")->y);
    TEST_ASSERT_TRUE(line->x <= item("a")->x && item("b")->x + item("b")->w <= line->x + line->w + 0.01f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, line->x + line->w / 2, item("c")->x + item("c")->w / 2);
    shows("y=a/bc", "y = a/b*c");
    shows("y=a/bc", "y = a/(b*c)");
}

static void test_math_power(void) {
    shows("y=Ae−kx+B", "y = A*exp(-k*x) + B");
    TEST_ASSERT_TRUE(item("k")->y < item("e")->y);
    TEST_ASSERT_TRUE(item("k")->size < item("e")->size);
    TEST_ASSERT_EQUAL_FLOAT(0, item("B")->y);
    shows("y=(a+b)2", "y = (a + b)^2");
    shows("y=(ab)2", "y = (a*b)^2");
    shows("y=ab2", "y = a*b^2");
    shows("y=(ab)c", "y = (a^b)^c");
    shows("y=abc", "y = a^b^c");
    shows("y=(−a)2", "y = (-a)^2");
    shows("y=−a2", "y = -a^2");
}

static void test_math_parentheses_and_signs(void) {
    shows("y=a−(b+c)", "y = a - (b + c)");
    shows("y=a−(b−c)", "y = a - (b - c)");
    shows("y=a+b−c", "y = a + (b - c)");
    shows("y=a(b+c)", "y = a*(b + c)");
    shows("y=−(a+b)", "y = -(a + b)");
    shows("y=a−b", "y = a + -b");
    shows("y=a+b", "y = a - -b");
    shows("y=−a/b", "y = (-a)/b");
    shows("y=a/b−c", "y = a/(b - c)");
}

static void test_math_products_stay_readable(void) {
    shows("y=2x", "y = 2*x");
    shows("y=x⋅2", "y = x*2");
    shows("y=2×3", "y = 2*3");
    shows("y=5×10b", "y = 5*10^b");
    shows("y=rate⋅time", "y = rate*time");
    shows("y=5×10−6x", "y = 5e-6*x");
    shows("y=2πx", "y = 2*pi*x");
}

static void test_math_names(void) {
    shows("y=kref", "y = k_ref");
    TEST_ASSERT_TRUE(item("ref")->y > 0 && item("ref")->size < item("k")->size);
    TEST_ASSERT_EQUAL_INT(PE_MATH_ITALIC, item("k")->font);
    TEST_ASSERT_EQUAL_INT(PE_MATH_ROMAN, item("ref")->font);
    shows("y=k0", "y = k0");
    TEST_ASSERT_TRUE(item("0")->y > 0);
    shows("y=μmax", "y = mu_max");
    shows("y=β1", "y = beta1");
    shows("y=Δ", "y = Delta");
    shows("y=ka,b", "y = k_a_b");
    /* a subscript would make these read as a logarithm to a base, or a maximum over something */
    shows("y=log_n", "y = log_n");
    shows("y=max_rate", "y = max_rate");
    shows("y=a_", "y = a_");
    shows("y=rate", "y = rate");
    TEST_ASSERT_EQUAL_INT(PE_MATH_ROMAN, item("rate")->font);
}

static void test_math_functions(void) {
    shows("y=ln(x)", "y = log(x)"); /* log is the natural logarithm here */
    shows("y=log10(x)", "y = log10(x)");
    TEST_ASSERT_TRUE(item("10")->y > 0);
    shows("y=sin(x)", "y = sin(x)");
    shows("y=|x|", "y = abs(x)");
    shows("y=min(a,b+c)", "y = min(a, b + c)");
    shows("y=√/x+1", "y = sqrt(x + 1)");
    TEST_ASSERT_TRUE(item(NULL)->y < item("x")->y);
    shows("y={aifx≤cbotherwise", "y = if(x <= c, a, b)");
    TEST_ASSERT_TRUE(item("a")->y < item("b")->y);
    shows("y={aifx<cbifx<dgotherwise", "y = if(x < c, a, if(x < d, b, g))");
    shows("y=2({aifx>cbotherwise)", "y = 2*if(x > c, a, b)");
}

static void test_math_fractions_in_exponents_use_a_slash(void) {
    shows("y=10(a−b)/z", "y = 10^((a - b)/z)");
    TEST_ASSERT_EQUAL_FLOAT(item("a")->y, item("z")->y);
    shows("y=ea/(bc)", "y = exp(a/(b*c))");
    shows("y=ea/b/c", "y = exp(a/b/c)");
    shows("y=ea/(b/c)", "y = exp(a/(b/c))");
    shows("y=e−(a/b)(1/x−1/c)", "y = exp(-a/b*(1/x - 1/c))");
    shows("y=eab/c", "y = exp(a*b/c)");
}

static void test_math_brackets_grow(void) {
    shows("y=a(b+c)", "y = a*(b + c)");
    TEST_ASSERT_EQUAL_INT(PE_MATH_ROMAN, item("(")->font);
    shows("y=a(1+b/c)", "y = a*(1 + b/c)");
    TEST_ASSERT_EQUAL_INT(PE_MATH_TALL, item("(")->font);
    shows("y=/a/b/", "y = abs(a/b)"); /* tall bars are drawn as lines, which fonts do not have */
    TEST_ASSERT_TRUE(math.items[2].rule && math.items[2].size > 25 && math.items[2].w < 2);
}

static void test_math_derivative_heading(void) {
    TEST_ASSERT_TRUE(lay("y = x", "k_a", NULL));
    TEST_ASSERT_EQUAL_STRING("∂y/∂ka=x", dump);
}

static void test_math_values(void) {
    static char values[8][PE_NAME_CAP];
    const char *src = "y = A*exp(-k*x) + B";
    TEST_ASSERT_TRUE(lay(src, NULL, NULL));
    const char *const want[][2] = {{"A", "4.012"}, {"k", "-0.470"}, {"B", "-3.1e-07"}};
    for (int i = 0; i < prog.nname; i++)
        for (int j = 0; j < 3; j++)
            if (!strcmp(prog.names[i], want[j][0])) snprintf(values[i], sizeof values[i], "%s", want[j][1]);
    TEST_ASSERT_TRUE(lay(src, NULL, (const char (*)[PE_NAME_CAP])values));
    TEST_ASSERT_EQUAL_STRING("y=4.012e0.470x−3.1×10−7", dump);
}

static int measured;
static f32 counting(void *user, PeMathFont font, f32 size, const char *text) {
    measured++;
    return half_em(user, font, size, text);
}
static void test_math_nested_cases_cost_no_more(void) {
    char src[400] = "y = ";
    for (int i = 0; i < 12; i++) strcat(src, "if(x < c, ");
    strcat(src, "a");
    for (int i = 0; i < 12; i++) strcat(src, ", b)");
    TEST_ASSERT_TRUE(lay(src, NULL, NULL));
    const PeMathMeasure m = {counting, NULL};
    measured = 0;
    TEST_ASSERT_TRUE(pe_math_equation(&math, &m, 20, "y", NULL, &prog, prog.st[0].node, NULL));
    TEST_ASSERT_LESS_THAN_INT(300, measured); /* each piece once */
}

static void test_math_too_deep(void) {
    static char src[8192] = "y = a";
    for (int i = 0; i < 1000; i++) strcat(src, " + a");
    TEST_ASSERT_FALSE(lay(src, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(0, math.n);
    pe_math_free(&math);
    pe_program_free(&prog);
}

void suite_math(void) {
    RUN_TEST(test_math_fraction);
    RUN_TEST(test_math_power);
    RUN_TEST(test_math_parentheses_and_signs);
    RUN_TEST(test_math_products_stay_readable);
    RUN_TEST(test_math_names);
    RUN_TEST(test_math_functions);
    RUN_TEST(test_math_fractions_in_exponents_use_a_slash);
    RUN_TEST(test_math_brackets_grow);
    RUN_TEST(test_math_derivative_heading);
    RUN_TEST(test_math_values);
    RUN_TEST(test_math_nested_cases_cost_no_more);
    RUN_TEST(test_math_too_deep);
}
