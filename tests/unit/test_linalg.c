#include "core/linalg.h"
#include "suites.h"
#include "unity.h"
#include <math.h>

static void test_qr_solves(void) {
    /* b = A*(1,-2,3) plus a residual orthogonal to the columns of A */
    double A[18] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 0, 0, 1, 1, 0, 0, 0}, b[6] = {1, -2, 3, -1, 1, 5}, x[3];
    TEST_ASSERT_TRUE(pe_qr_solve(A, 6, 3, b, x));
    TEST_ASSERT_DOUBLE_WITHIN(1e-12, 1, x[0]);
    TEST_ASSERT_DOUBLE_WITHIN(1e-12, -2, x[1]);
    TEST_ASSERT_DOUBLE_WITHIN(1e-12, 3, x[2]);
    double S[4] = {1, 2, 2, 4}, r[2] = {1, 2};
    TEST_ASSERT_FALSE(pe_qr_solve(S, 2, 2, r, x));
}

static void test_svd_recovers_chosen_values(void) {
    /* A = U diag(1, 1e-6, 1e-12) V' with U and V built from plane rotations */
    const double want[3] = {1, 1e-6, 1e-12}, c = cos(0.7), s = sin(0.7), d = cos(1.1), e = sin(1.1);
    const double U[5][3] = {{c, -s, 0}, {s * d, c * d, -e}, {s * e, c * e, d}, {0, 0, 0}, {0, 0, 0}};
    const double W[3][3] = {{d, 0, -e}, {-e * s, c, -d * s}, {e * c, s, d * c}};
    double A[15], got[3], V[9];
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 3; j++) {
            A[3 * i + j] = 0;
            for (int k = 0; k < 3; k++) A[3 * i + j] += U[i][k] * want[k] * W[j][k];
        }
    pe_svd(A, 5, 3, got, V);
    for (int k = 0; k < 3; k++) {
        TEST_ASSERT_DOUBLE_WITHIN(1e-14, want[k], got[k]);
        double dot = 0;
        for (int j = 0; j < 3; j++) dot += V[3 * j + k] * W[j][k];
        TEST_ASSERT_DOUBLE_WITHIN(1e-3, 1, fabs(dot));
    }
}

void suite_linalg(void) {
    RUN_TEST(test_qr_solves);
    RUN_TEST(test_svd_recovers_chosen_values);
}
