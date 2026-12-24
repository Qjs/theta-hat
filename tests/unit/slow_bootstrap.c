/* Do 95% bootstrap intervals hold the truth about 95% of the time, and how do they compare with the
 * quick ones? The same for the bands: do they hold the true curve and one new measurement? Simulated data
 * sets with normal noise, or with gamma errors. */
#include "core/bootstrap.h"
#include "core/likelihood.h"
#include "core/rng.h"
#include "helpers.h"
#include "q_util.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { REFITS = 1000 };
static bool curved, gamma_errors;

void setUp(void) {}
void tearDown(void) {}

static f64 measure(f64 m, u64 *seed) { return gamma_errors ? pe_lik_draw(PE_GAMMA, m, 8, seed) : pe_lik_draw(PE_NORMAL, m, 0.5, seed); }
static bool holds(const f64 limits[2], f64 v) { return limits[0] <= v && v <= limits[1]; }

static void test_bootstrap_coverage(void) {
    static const f64 at[] = {0.5, 1, 1.5, 2, 3, 4, 5, 6, 8, 10};
    const int sets = 1000;
    const f64 want[2] = {curved ? 10 : 2, curved ? 3 : 1};
    char csv[1000] = "x,y\n";
    for (int i = 0; i < ARRAY_LEN(at); i++) sprintf(csv + strlen(csv), "%g,1\n", at[i]);
    Case c;
    case_open(&c, curved ? "y = a*x/(b + x)" : gamma_errors ? "y = a*x + b\nobjective gamma" : "y = a*x + b", csv);
    u64 seed = 20261223;
    enum { PLACES = 3 };
    static const f64 places[PLACES] = {0.5, 4, 14}; /* the last is beyond the data */
    u64 later = 7;                                  /* for new measurements, so that the data sets stay the same */
    int curve[3][PLACES] = {{0}}, one[3][PLACES] = {{0}}, none = 0;
    f64 *work = NULL;
    int quick[2] = {0}, boot[2][2] = {{0}}, below[3] = {0}, above[3] = {0};
    for (int s = 0; s < sets; s++) {
        for (int i = 0; i < c.data.nobs; i++) {
            const f64 x = at[i];
            c.data.obs_y[i] = measure(curved ? want[0] * x / (want[1] + x) : want[0] * x + want[1], &seed);
        }
        PeFitStatus status;
        PeStats q;
        PeDiags d;
        pe_diag_clear(&d);
        PeFit *f = case_fit(&c, &status, "a", want[0], "b", want[1], NULL);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, status);
        TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d) && q.intervals_ok);
        f64 truth[PLACES], next[PLACES], ci[2], pi[2];
        for (int k = 0; k < PLACES; k++) {
            const f64 x = places[k];
            truth[k] = curved ? want[0] * x / (want[1] + x) : want[0] * x + want[1];
            next[k] = measure(truth[k], &later);
            f64 y;
            TEST_ASSERT_TRUE(pe_band(&c.p, pe_fit_params(f), &q, 0.95, &(PeBandRequest){0, -1, 0, &x, 0, 0, 1}, NULL, &y, ci, pi, NULL));
            curve[0][k] += holds(ci, truth[k]), one[0][k] += holds(pi, next[k]);
        }
        const int index[2] = {case_index(&c, "a", 0), case_index(&c, "b", 0)};
        for (int k = 0; k < 2; k++) quick[k] += q.lo[index[k]] <= want[k] && want[k] <= q.hi[index[k]];
        below[0] += want[1] < q.lo[index[1]], above[0] += want[1] > q.hi[index[1]];
        for (int way = 0; way < 2; way++) {
            const PeBootOptions o = {way ? PE_BOOT_ROW : gamma_errors ? PE_BOOT_FITTED : PE_BOOT_RESIDUAL, REFITS, (u64)s};
            PeBoot *b = pe_boot_begin(&c.p, pe_fit_params(f), NULL, NULL, &q, &o, &d);
            TEST_ASSERT_NOT_NULL(b);
            while (!pe_boot_step(b, 1000)) {}
            TEST_ASSERT_TRUE(pe_boot_summarise(b, 0.95, &d));
            const PeBootResult *r = pe_boot_result(b);
            for (int k = 0; k < 2; k++) boot[way][k] += r->lo[index[k]] <= want[k] && want[k] <= r->hi[index[k]];
            below[1 + way] += want[1] < r->lo[index[1]], above[1 + way] += want[1] > r->hi[index[1]];
            if (!work) work = malloc(pe_boot_limits_work(b) * sizeof *work);
            for (int k = 0; k < PLACES; k++) {
                none += !pe_boot_limits(b, 0, 0, &places[k], 0.95, ci, pi, work);
                curve[1 + way][k] += holds(ci, truth[k]), one[1 + way][k] += holds(pi, next[k]);
            }
            pe_boot_free(b);
        }
        pe_stats_free(&q);
        pe_fit_free(f);
    }
    case_close(&c);
    free(work);
    const f64 n = sets;
    printf("%s, %d points: quick a %.3f b %.3f (b misses %.3f/%.3f)\n", curved ? "curved" : gamma_errors ? "gamma" : "line", ARRAY_LEN(at), quick[0] / n, quick[1] / n, below[0] / n, above[0] / n);
    for (int way = 0; way < 2; way++)
        printf("  %s: a %.3f b %.3f (b misses %.3f/%.3f)\n", way ? "rows" : gamma_errors ? "fitted" : "residuals", boot[way][0] / n, boot[way][1] / n, below[1 + way] / n, above[1 + way] / n);
    for (int way = 0; way < 3; way++)
        for (int k = 0; k < PLACES; k++)
            printf("  %s at %g: curve %.3f new measurement %.3f\n", way == 0 ? "quick" : way == 1 ? "errors" : "rows", places[k], curve[way][k] / n, one[way][k] / n);
    printf("  points without limits: %d\n", none);
    TEST_ASSERT_LESS_THAN_INT(PLACES * 2 * sets / 50, none);
    for (int way = 0; way < 3; way++)
        for (int k = 0; k < PLACES; k++) {
            TEST_ASSERT_DOUBLE_WITHIN(0.03, 0.95, curve[way][k] / n);
            TEST_ASSERT_DOUBLE_WITHIN(0.03, 0.95, one[way][k] / n);
        }
    for (int k = 0; k < 2; k++) {
        TEST_ASSERT_DOUBLE_WITHIN(0.02, 0.95, boot[0][k] / n);
        TEST_ASSERT_DOUBLE_WITHIN(0.04, 0.95, boot[1][k] / n);
    }
    /* For a curved model the quick interval misses mostly on one side. The bootstrap is even. */
    if (!gamma_errors) TEST_ASSERT_DOUBLE_WITHIN(0.02, 0, (above[1] - below[1]) / n);
    if (curved) TEST_ASSERT_TRUE(above[0] - below[0] > 2 * (above[1] - below[1]) && above[0] > 2 * below[0]);
}

int main(int argc, char **argv) {
    curved = argc > 1 && !strcmp(argv[1], "curved");
    gamma_errors = argc > 1 && !strcmp(argv[1], "gamma");
    UNITY_BEGIN();
    RUN_TEST(test_bootstrap_coverage);
    return UNITY_END();
}
