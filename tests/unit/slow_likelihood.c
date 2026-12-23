/* Simulated data for each distribution. Do 95% intervals hold the truth 95% of the time, and how
 * often does AICc pick the distribution the data came from? */
#include "core/likelihood.h"
#include "core/rng.h"
#include "core/stats.h"
#include "helpers.h"
#include "q_util.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { SETS = 10000 };
static PeObjective kind;

void setUp(void) {}
void tearDown(void) {}

static f64 aicc_as(Case *c, PeObjective o) {
    PeStats q;
    PeDiags d;
    PeFitStatus st;
    pe_diag_clear(&d);
    c->model.objective = o;
    PeFit *f = case_fit(c, &st, "a", 10.0, "k", 0.1, NULL);
    const bool ok = st == PE_FIT_CONVERGED && pe_stats_build(&c->p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d) && q.intervals_ok;
    const f64 aicc = ok ? q.aicc : INFINITY;
    if (ok) pe_stats_free(&q);
    pe_fit_free(f);
    c->model.objective = kind;
    return aicc;
}

static void coverage(int points, f64 scatter) {
    const f64 want[2] = {10, 0.15}, probe = 4.3, truth = want[0] * exp(-want[1] * probe);
    char csv[4000] = "x,y\n", model[80];
    for (int i = 0; i < points; i++) sprintf(csv + strlen(csv), "%.17g,1\n", i * 10.0 / (points - 1));
    snprintf(model, sizeof model, "y = a*exp(-k*x)\nobjective %s", pe_objective_name(kind));
    Case c;
    case_open(&c, model, csv);
    u64 seed = 20261223;
    int in[5] = {0}, right = 0, compared = 0;
    for (int s = 0; s < SETS; s++) {
        for (int i = 0; i < c.data.nobs; i++) {
            const f64 m = want[0] * exp(-want[1] * c.data.in[c.data.obs_row[i]]);
            do c.data.obs_y[i] = pe_lik_draw(kind, m, scatter, &seed);
            while (kind == PE_NORMAL && c.data.obs_y[i] <= 0); /* so that all three can be compared; hardly ever with this noise */
        }
        PeFitStatus st;
        PeStats q;
        PeDiags d;
        pe_diag_clear(&d);
        PeFit *f = case_fit(&c, &st, "a", 8.0, "k", 0.1, NULL);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, st);
        TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d) && q.intervals_ok);
        for (int k = 0; k < 2; k++) {
            const int j = case_index(&c, k ? "k" : "a", 0);
            in[k] += q.lo[j] <= want[k] && want[k] <= q.hi[j];
        }
        in[2] += q.scatter_lo <= scatter && scatter <= q.scatter_hi;
        f64 held[1] = {0}, y, ci[2], pi[2];
        const PeBandRequest r = {0, 0, 0, held, probe, probe, 1};
        TEST_ASSERT_TRUE(pe_band(&c.p, pe_fit_params(f), &q, 0.95, &r, NULL, &y, ci, pi, NULL));
        const f64 fresh = pe_lik_draw(kind, truth, scatter, &seed);
        in[3] += ci[0] <= truth && truth <= ci[1];
        in[4] += pi[0] <= fresh && fresh <= pi[1];
        if (s % 10 == 0) {
            compared++;
            bool best = true;
            for (int o = PE_NORMAL; o <= PE_GAMMA; o++) best = best && ((PeObjective)o == kind || aicc_as(&c, (PeObjective)o) > q.aicc);
            right += best;
        }
        pe_stats_free(&q);
        pe_fit_free(f);
    }
    case_close(&c);
    static const char *const what[] = {"a", "k", "scatter", "curve", "new measurement"};
    printf("%s, %d points, scatter %g:", pe_objective_name(kind), points, scatter);
    for (int k = 0; k < 5; k++) printf(" %s %.4f", what[k], (f64)in[k] / SETS);
    printf("; AICc picks it %.2f\n", (f64)right / compared);
    /* The even interval of a parameter is an approximation, which a scale under strong scatter strains most. */
    for (int k = 0; k < 5; k++) TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(points < 20 || k < 2 ? 0.02 : 0.012, 0.95, (f64)in[k] / SETS, what[k]);
    TEST_ASSERT_TRUE(right > (points < 20 ? 0.38 : 0.6) * compared); /* chance would be a third */
}

static void test_ten_points(void) { coverage(10, kind == PE_GAMMA ? 6 : kind == PE_LOGNORMAL ? 0.4 : 0.6); }
static void test_forty_points(void) { coverage(40, kind == PE_GAMMA ? 6 : kind == PE_LOGNORMAL ? 0.4 : 0.6); }
static void test_strong_scatter(void) { coverage(40, kind == PE_GAMMA ? 1.5 : kind == PE_LOGNORMAL ? 0.9 : 0.8); }

int main(int argc, char **argv) {
    kind = argc < 2 || !strcmp(argv[1], "normal") ? PE_NORMAL : !strcmp(argv[1], "gamma") ? PE_GAMMA : PE_LOGNORMAL;
    UNITY_BEGIN();
    RUN_TEST(test_ten_points);
    RUN_TEST(test_forty_points);
    RUN_TEST(test_strong_scatter);
    return UNITY_END();
}
