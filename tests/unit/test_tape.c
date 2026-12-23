#include "core/tape.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>

static void test_tape_validation(void) {
    f64 c[] = {2};
    PeIns ins[] = {{PE_T_MUL, 0, 1, 0}, {PE_T_ADD, 2, 0, 0}};
    int out[] = {3};
    PeTape t = {1, 1, 2, 1, c, ins, out};
    TEST_ASSERT_TRUE(pe_tape_validate(&t));
    f64 x = 5, y, reg[4];
    TEST_ASSERT_TRUE(pe_tape_eval(&t, &x, &y, reg));
    TEST_ASSERT_EQUAL_DOUBLE(15, y);

    ins[1].a = 3; /* itself */
    TEST_ASSERT_FALSE(pe_tape_validate(&t));
    ins[1].a = 4;
    TEST_ASSERT_FALSE(pe_tape_validate(&t));
    ins[1].a = -1;
    TEST_ASSERT_FALSE(pe_tape_validate(&t));
    ins[1].a = 2;
    ins[1].op = PE_T_COUNT;
    TEST_ASSERT_FALSE(pe_tape_validate(&t));
    ins[1].op = PE_T_ADD;
    out[0] = 4;
    TEST_ASSERT_FALSE(pe_tape_validate(&t));
}

static void test_tape_ignores_unselected_branch(void) {
    /* x > 0 ? log(x) : x, written as SELECT(0 < x, log(x), x) */
    f64 c[] = {0};
    PeIns ins[] = {{PE_T_LT, 1, 0, 0}, {PE_T_LOG, 0, 0, 0}, {PE_T_SELECT, 2, 3, 0}};
    int out[] = {4};
    PeTape t = {1, 1, 3, 1, c, ins, out};
    TEST_ASSERT_TRUE(pe_tape_validate(&t));
    f64 x = -1, y, reg[5];
    TEST_ASSERT_TRUE(pe_tape_eval(&t, &x, &y, reg));
    TEST_ASSERT_EQUAL_DOUBLE(-1, y);
    ins[2].b = 0;
    ins[2].c = 3; /* now the failing branch is taken */
    TEST_ASSERT_FALSE(pe_tape_eval(&t, &x, &y, reg));
}

void suite_tape(void) {
    RUN_TEST(test_tape_validation);
    RUN_TEST(test_tape_ignores_unselected_branch);
}
