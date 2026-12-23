/* Do 95% bootstrap intervals hold the truth about 95% of the time, and how do they compare with the
 * quick ones? Simulated data sets with normal noise. */
#include "core/bootstrap.h"
#include "core/rng.h"
#include "helpers.h"
#include "q_util.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { REFITS = 1000 };
static bool curved;

void setUp(void) {}
void tearDown(void) {}

static f64 normal(u64 *seed) {
    const f64 u = 1 - pe_random_unit(seed), v = pe_random_unit(seed);
    return sqrt(-2 * log(u)) * cos(2 * 3.14159265358979323846 * v);
}

static void test_bootstrap_coverage(void) {
    static const f64 at[] = {0.5, 1, 1.5, 2, 3, 4, 5, 6, 8, 10};
    const int sets = 1000;
    const f64 noise = 0.5, want[2] = {curved ? 10 : 2, curved ? 3 : 1};
    char csv[1000] = "x,y\n";
    for (int i = 0; i < ARRAY_LEN(at); i++) sprintf(csv + strlen(csv), "%g,1\n", at[i]);
    Case c;
    case_open(&c, curved ? "y = a*x/(b + x)" : "y = a*x + b", csv);
    u64 seed = 20261223;
    int quick[2] = {0}, boot[2][2] = {{0}}, below[3] = {0}, above[3] = {0};
    for (int s = 0; s < sets; s++) {
        for (int i = 0; i < c.data.nobs; i++) {
            const f64 x = at[i];
            c.data.obs_y[i] = (curved ? want[0] * x / (want[1] + x) : want[0] * x + want[1]) + noise * normal(&seed);
        }
        PeFitStatus status;
        PeStats q;
        PeDiags d;
        pe_diag_clear(&d);
        PeFit *f = case_fit(&c, &status, "a", want[0], "b", want[1], NULL);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, status);
        TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d) && q.intervals_ok);
        const int index[2] = {case_index(&c, "a", 0), case_index(&c, "b", 0)};
        for (int k = 0; k < 2; k++) quick[k] += q.lo[index[k]] <= want[k] && want[k] <= q.hi[index[k]];
        below[0] += want[1] < q.lo[index[1]], above[0] += want[1] > q.hi[index[1]];
        for (int way = 0; way < 2; way++) {
            const PeBootOptions o = {way ? PE_BOOT_ROW : PE_BOOT_RESIDUAL, REFITS, (u64)s};
            PeBoot *b = pe_boot_begin(&c.p, pe_fit_params(f), NULL, NULL, &q, &o, &d);
            TEST_ASSERT_NOT_NULL(b);
            while (!pe_boot_step(b, 1000)) {}
            TEST_ASSERT_TRUE(pe_boot_summarise(b, 0.95, &d));
            const PeBootResult *r = pe_boot_result(b);
            for (int k = 0; k < 2; k++) boot[way][k] += r->lo[index[k]] <= want[k] && want[k] <= r->hi[index[k]];
            below[1 + way] += want[1] < r->lo[index[1]], above[1 + way] += want[1] > r->hi[index[1]];
            pe_boot_free(b);
        }
        pe_stats_free(&q);
        pe_fit_free(f);
    }
    case_close(&c);
    const f64 n = sets;
    printf("%s, %d points: quick a %.3f b %.3f (b misses %.3f/%.3f)\n", curved ? "curved" : "line", ARRAY_LEN(at), quick[0] / n, quick[1] / n, below[0] / n, above[0] / n);
    for (int way = 0; way < 2; way++)
        printf("  %s: a %.3f b %.3f (b misses %.3f/%.3f)\n", way ? "rows" : "residuals", boot[way][0] / n, boot[way][1] / n, below[1 + way] / n, above[1 + way] / n);
    for (int k = 0; k < 2; k++) {
        TEST_ASSERT_DOUBLE_WITHIN(0.02, 0.95, boot[0][k] / n);
        TEST_ASSERT_DOUBLE_WITHIN(0.04, 0.95, boot[1][k] / n);
    }
    /* For a curved model the quick interval misses mostly on one side. The bootstrap is even. */
    TEST_ASSERT_DOUBLE_WITHIN(0.02, 0, (above[1] - below[1]) / n);
    if (curved) TEST_ASSERT_TRUE(above[0] - below[0] > 2 * (above[1] - below[1]) && above[0] > 2 * below[0]);
}

int main(int argc, char **argv) {
    curved = argc > 1 && !strcmp(argv[1], "curved");
    UNITY_BEGIN();
    RUN_TEST(test_bootstrap_coverage);
    return UNITY_END();
}
