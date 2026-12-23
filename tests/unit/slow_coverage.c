/* Do 95% intervals hold the truth 95% of the time? 20,000 simulated data sets with normal noise. */
#include "core/rng.h"
#include "core/stats.h"
#include "helpers.h"
#include "q_util.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { SETS = 20000, POINTS = 30 };
static bool decay;

void setUp(void) {}
void tearDown(void) {}

static f64 truth(f64 x) { return decay ? 10 * exp(-0.3 * x) + 1 : 2 * x + 1; }
static f64 normal(u64 *seed) {
    const f64 u = 1 - pe_random_unit(seed), v = pe_random_unit(seed);
    return sqrt(-2 * log(u)) * cos(2 * 3.14159265358979323846 * v);
}

static void test_coverage(void) {
    const f64 noise = 0.5, probe = 4.3, want[3] = {decay ? 10 : 2, 1, 0.3};
    const char *names[3] = {"a", "b", "k"};
    const int np = decay ? 3 : 2;
    char csv[4000] = "x,y\n";
    for (int i = 0; i < POINTS; i++) sprintf(csv + strlen(csv), "%.17g,1\n", i * 10.0 / (POINTS - 1));
    Case c;
    case_open(&c, decay ? "y = a*exp(-k*x) + b" : "y = a*x + b", csv);
    u64 seed = 20261223;
    int in_param[3] = {0}, in_curve = 0, in_new = 0;
    for (int s = 0; s < SETS; s++) {
        for (int i = 0; i < c.data.nobs; i++) c.data.obs_y[i] = truth(c.data.in[c.data.obs_row[i]]) + noise * normal(&seed);
        PeFitStatus st;
        PeStats q;
        PeDiags d;
        pe_diag_clear(&d);
        PeFit *f = decay ? case_fit(&c, &st, "a", 8.0, "b", 0.0, "k", 0.5, NULL) : case_fit(&c, &st, "a", 1.0, "b", 0.0, NULL);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, st);
        TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d));
        TEST_ASSERT_TRUE_MESSAGE(q.intervals_ok, q.why_not);
        for (int k = 0; k < np; k++) {
            const int j = case_index(&c, names[k], 0);
            in_param[k] += q.lo[j] <= want[k] && want[k] <= q.hi[j];
        }
        f64 held[1] = {0}, y, ci[2], pi[2];
        const PeBandRequest r = {0, 0, 0, held, probe, probe, 1};
        TEST_ASSERT_TRUE(pe_band(&c.p, pe_fit_params(f), &q, 0.95, &r, NULL, &y, ci, pi, NULL));
        const f64 fresh = truth(probe) + noise * normal(&seed);
        in_curve += ci[0] <= truth(probe) && truth(probe) <= ci[1];
        in_new += pi[0] <= fresh && fresh <= pi[1];
        pe_stats_free(&q);
        pe_fit_free(f);
    }
    case_close(&c);
    const f64 n = SETS;
    for (int k = 0; k < np; k++) printf("%s: parameter %s %.4f\n", decay ? "decay" : "line", names[k], in_param[k] / n);
    printf("%s: curve %.4f, new measurement %.4f\n", decay ? "decay" : "line", in_curve / n, in_new / n);
    for (int k = 0; k < np; k++) TEST_ASSERT_DOUBLE_WITHIN(0.008, 0.95, in_param[k] / n);
    TEST_ASSERT_DOUBLE_WITHIN(0.008, 0.95, in_curve / n);
    TEST_ASSERT_DOUBLE_WITHIN(0.008, 0.95, in_new / n);
}

int main(int argc, char **argv) {
    decay = argc > 1 && !strcmp(argv[1], "decay");
    UNITY_BEGIN();
    RUN_TEST(test_coverage);
    return UNITY_END();
}
