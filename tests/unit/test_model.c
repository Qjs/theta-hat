#include "core/model.h"
#include "suites.h"
#include "unity.h"
#include <string.h>

typedef struct {
    PeProgram p;
    PeModel m;
    PeDiags errors, hints;
    bool ok;
} Built;

static Built build(const char *src, const char *const *cols, int ncols) {
    Built b;
    pe_diag_clear(&b.errors);
    pe_diag_clear(&b.hints);
    TEST_ASSERT_TRUE_MESSAGE(pe_parse(src, strlen(src), &b.p, &b.errors), src);
    b.ok = pe_model_build(&b.p, cols, ncols, &b.m, &b.errors, &b.hints);
    return b;
}
static void drop(Built *b) {
    pe_model_free(&b->m);
    pe_program_free(&b->p);
}

static void test_model_roles(void) {
    const char *cols[] = {"run", "x", "T", "y", "notes"};
    Built b = build("y = A*exp(-k*x)+B\nk = kr*exp(-E*(1/T-1/Tr))\nfixed Tr = 300\nper_run A", cols, 5);
    TEST_ASSERT_TRUE_MESSAGE(b.ok, b.errors.n ? b.errors.items[0].msg : "");
    TEST_ASSERT_EQUAL_INT(2, b.m.ninput);
    TEST_ASSERT_EQUAL_INT(4, b.m.nparam);
    TEST_ASSERT_EQUAL_INT(2, b.m.neq);
    TEST_ASSERT_EQUAL_INT(1, b.m.noutput);
    TEST_ASSERT_EQUAL_INT(1, pe_model_find(&b.m, "x")->column);
    TEST_ASSERT_EQUAL_INT(PE_INPUT, pe_model_find(&b.m, "T")->role);
    TEST_ASSERT_EQUAL_INT(PE_PARAM_RUN, pe_model_find(&b.m, "A")->role);
    TEST_ASSERT_EQUAL_INT(PE_PARAM, pe_model_find(&b.m, "B")->role);
    TEST_ASSERT_EQUAL_INT(PE_PARAM, pe_model_find(&b.m, "kr")->role);
    TEST_ASSERT_EQUAL_INT(PE_PARAM, pe_model_find(&b.m, "E")->role);
    TEST_ASSERT_EQUAL_INT(PE_FIXED, pe_model_find(&b.m, "Tr")->role);
    TEST_ASSERT_EQUAL_DOUBLE(300, pe_model_find(&b.m, "Tr")->fixed);
    TEST_ASSERT_TRUE(pe_model_find(&b.m, "y")->is_output);
    TEST_ASSERT_FALSE(pe_model_find(&b.m, "k")->is_output);
    TEST_ASSERT_LESS_THAN_INT(pe_model_find(&b.m, "y")->slot, pe_model_find(&b.m, "k")->slot);
    TEST_ASSERT_NULL(pe_model_find(&b.m, "notes"));
    TEST_ASSERT_EQUAL_INT(-1, b.m.weight_column);
    drop(&b);
}

static void test_model_names_are_not_special(void) {
    const char *c1[] = {"run", "x", "T", "y"}, *c2[] = {"run", "alpha", "q7", "Zed"};
    Built a = build("y = A*exp(-k*x)+B\nk = kr*exp(-E*(1/T-1/Tr))\nfixed Tr = 300\nper_run A", c1, 4);
    Built b = build("Zed = m*exp(-w*alpha)+t\nw = u*exp(-d*(1/q7-1/s))\nfixed s = 300\nper_run m", c2, 4);
    TEST_ASSERT_TRUE(a.ok && b.ok);
    TEST_ASSERT_EQUAL_INT(a.m.nsym, b.m.nsym);
    for (int i = 0; i < a.m.nsym; i++) {
        TEST_ASSERT_EQUAL_INT(a.m.sym[i].role, b.m.sym[i].role);
        TEST_ASSERT_EQUAL_INT(a.m.sym[i].slot, b.m.sym[i].slot);
        TEST_ASSERT_EQUAL_INT(a.m.sym[i].column, b.m.sym[i].column);
    }
    drop(&a);
    drop(&b);
}

static void refuse(const char *src, const char *const *cols, int ncols, int line, const char *f1, const char *f2) {
    Built b = build(src, cols, ncols);
    TEST_ASSERT_FALSE_MESSAGE(b.ok, src);
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, b.errors.n, src);
    TEST_ASSERT_EQUAL_INT_MESSAGE(line, b.errors.items[0].line, b.errors.items[0].msg);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(b.errors.items[0].msg, f1), b.errors.items[0].msg);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(b.errors.items[0].msg, f2), b.errors.items[0].msg);
    drop(&b);
}

static void test_model_errors(void) {
    const char *cols[] = {"x", "T", "y"};
    refuse("y = x\naa = bb\nbb = aa", cols, 3, 2, "circular", "bb");
    refuse("y = y + x", cols, 3, 1, "circular", "y");
    refuse("y = x\ny = 2*x", cols, 3, 2, "already defined", "line 1");
    refuse("y = a*x\nfixed T = 3", cols, 3, 2, "T", "data column");
    refuse("y = a*x\nper_run q", cols, 3, 2, "q", "not used");
    refuse("y = a*x\nper_run x", cols, 3, 2, "x", "data column");
    refuse("y = a*x\nfixed a = 1/0", cols, 3, 2, "a", "finite");
    refuse("y = a*x\nobjective least_squares weights w", cols, 3, 2, "w", "column");
    refuse("y = a*x\nobjective least_squares\nobjective least_squares", cols, 3, 3, "objective", "line 2");
    refuse("y = a*x\nobjective least_squares\nobjective normal", cols, 3, 3, "Keep only one", "line 2");
    refuse("objective normal", cols, 3, 0, "To fit a distribution to one column", "y = middle");
    refuse("fixed a = 1", cols, 3, 0, "equation", "y =");
}

static void test_model_weights_are_not_inputs(void) {
    const char *cols[] = {"x", "w", "y"};
    Built b = build("y = a*x\nobjective least_squares weights w", cols, 3);
    TEST_ASSERT_TRUE(b.ok);
    TEST_ASSERT_EQUAL_INT(1, b.m.weight_column);
    TEST_ASSERT_EQUAL_INT(1, b.m.ninput);
    drop(&b);
}

static void test_model_without_data(void) {
    Built b = build("y = a*x", NULL, 0);
    TEST_ASSERT_TRUE(b.ok);
    TEST_ASSERT_EQUAL_INT(0, b.m.noutput);
    TEST_ASSERT_EQUAL_INT(2, b.m.nparam); /* x could be a column once data arrives */
    drop(&b);
}

static void test_model_case_hint(void) {
    const char *cols[] = {"Temp", "y"};
    Built b = build("y = a*temp", cols, 2);
    TEST_ASSERT_TRUE(b.ok);
    TEST_ASSERT_EQUAL_INT(1, b.hints.total);
    TEST_ASSERT_EQUAL_STRING("temp is treated as a parameter. Did you mean column Temp?", b.hints.items[0].msg);
    TEST_ASSERT_EQUAL_INT(7, b.hints.items[0].col);
    drop(&b);
    const char *under[] = {"flow_rate", "Y"};
    b = build("y = a*FlowRate", under, 2);
    TEST_ASSERT_EQUAL_INT(2, b.hints.total);
    drop(&b);
}

static void test_model_limits_inputs(void) {
    static char names[40][8];
    const char *cols[40];
    char src[400] = "y = 1";
    for (int i = 0; i < 33; i++) {
        names[i][0] = 'x';
        names[i][1] = (char)('0' + i / 10);
        names[i][2] = (char)('0' + i % 10);
        cols[i] = names[i];
        strcat(strcat(src, "+"), names[i]);
    }
    refuse(src, cols, 33, 1, "32", "input");
}

void suite_model(void) {
    RUN_TEST(test_model_roles);
    RUN_TEST(test_model_names_are_not_special);
    RUN_TEST(test_model_errors);
    RUN_TEST(test_model_weights_are_not_inputs);
    RUN_TEST(test_model_without_data);
    RUN_TEST(test_model_case_hint);
    RUN_TEST(test_model_limits_inputs);
}
