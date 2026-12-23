#include "core/highlight.h"
#include "core/rng.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <string.h>

static PeSpan spans[200];
static int count;
static const char *text;

static void color(const char *src, const PeModel *m) {
    text = src;
    count = pe_highlight(src, (int)strlen(src), m, spans, 200);
}
static void is(int i, const char *piece, PeHighlight style) {
    TEST_ASSERT_LESS_THAN_INT_MESSAGE(count, i, piece);
    TEST_ASSERT_EQUAL_INT_MESSAGE(strlen(piece), spans[i].len, piece);
    TEST_ASSERT_EQUAL_STRING_LEN(piece, text + spans[i].start, strlen(piece));
    TEST_ASSERT_EQUAL_INT_MESSAGE(style, spans[i].style, piece);
}

static void test_highlight_roles(void) {
    const char *src = "y = a*exp(-g) # note\ng = x/1.5e-3 + c\nfixed c = 2\nper_run a\nobjective least_squares weights w";
    PeProgram p;
    PeModel m;
    PeDiags d;
    pe_diag_clear(&d);
    const char *cols[] = {"x", "y", "w"};
    TEST_ASSERT_TRUE(pe_parse(src, strlen(src), &p, &d) && pe_model_build(&p, cols, 3, &m, &d, NULL));
    color(src, &m);
    is(0, "y", PE_HL_OUTPUT);
    is(1, "a", PE_HL_PARAM);
    is(2, "exp", PE_HL_FUNCTION);
    is(3, "g", PE_HL_EQUATION);
    is(4, "# note", PE_HL_COMMENT);
    is(5, "g", PE_HL_EQUATION);
    is(6, "x", PE_HL_INPUT);
    is(7, "1.5e-3", PE_HL_NUMBER);
    is(8, "c", PE_HL_FIXED);
    is(9, "fixed", PE_HL_KEYWORD);
    is(12, "per_run", PE_HL_KEYWORD);
    is(14, "objective", PE_HL_KEYWORD);
    is(15, "least_squares", PE_HL_KEYWORD);
    is(16, "weights", PE_HL_KEYWORD);
    is(17, "w", PE_HL_INPUT);
    pe_model_free(&m);
    pe_program_free(&p);
}

static void test_highlight_without_model(void) {
    color("objective gamma", NULL);
    TEST_ASSERT_EQUAL_INT(2, count);
    is(1, "gamma", PE_HL_KEYWORD);
    color("y = gamma*normal\ngamma", NULL); /* free for parameters anywhere else */
    TEST_ASSERT_EQUAL_INT(0, count);
    color("fixed k = 1.", NULL);
    TEST_ASSERT_EQUAL_INT(2, count);
    is(0, "fixed", PE_HL_KEYWORD);
    is(1, "1.", PE_HL_NUMBER);
    TEST_ASSERT_EQUAL_INT(1, pe_highlight("1 2 3", 5, NULL, spans, 1));
}

static void test_highlight_survives_anything(void) {
    u64 seed = 11;
    static const char pieces[] = "ab_1.9e+-*/^() #\n\r\t\xC3\xA9\xFF\x80=,<>";
    char src[80];
    for (int k = 0; k < 20000; k++) {
        const int n = (int)(pe_random(&seed) % 60);
        for (int i = 0; i < n; i++) src[i] = pieces[pe_random(&seed) % (sizeof pieces - 1)];
        count = pe_highlight(src, n, NULL, spans, 200);
        int end = 0;
        for (int i = 0; i < count; i++) {
            TEST_ASSERT_TRUE(spans[i].start >= end && spans[i].len > 0 && spans[i].start + spans[i].len <= n);
            TEST_ASSERT_TRUE((u32)spans[i].style < PE_HL_COUNT);
            end = spans[i].start + spans[i].len;
            TEST_ASSERT_NULL(memchr(src + spans[i].start, '\n', (size_t)spans[i].len));
        }
    }
}

void suite_highlight(void) {
    RUN_TEST(test_highlight_roles);
    RUN_TEST(test_highlight_without_model);
    RUN_TEST(test_highlight_survives_anything);
}
