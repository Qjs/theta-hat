#include "core/bootstrap.h"
#include "core/likelihood.h"
#include "helpers.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Case c;
static PeFit *fit;
static PeStats st;
static PeDiags d;

static PeBoot *begin(PeBootMethod method, int refits, u64 seed) {
    const PeBootOptions o = {method, refits, seed};
    pe_diag_clear(&d);
    return pe_boot_begin(&c.p, pe_fit_params(fit), NULL, NULL, &st, &o, &d);
}
static PeBoot *run(PeBootMethod method, int refits, u64 seed) {
    PeBoot *b = begin(method, refits, seed);
    TEST_ASSERT_NOT_NULL_MESSAGE(b, d.n ? d.items[0].msg : "refused without a message");
    while (!pe_boot_step(b, 1000)) {}
    TEST_ASSERT_TRUE_MESSAGE(pe_boot_summarise(b, 0.95, &d), d.n ? d.items[0].msg : "");
    return b;
}
static void stats(void) {
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(fit), NULL, NULL, pe_fit_sse(fit), 0.95, &st, &d));
}
static void done(void) {
    pe_stats_free(&st);
    pe_fit_free(fit);
    case_close(&c);
}
static void refuses(PeBootMethod method, const char *why) {
    PeBoot *b = begin(method, 200, 1);
    TEST_ASSERT_NULL(b);
    TEST_ASSERT_EQUAL_INT(1, d.n);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, why), d.items[0].msg);
}

/* The mean of n values has standard error s/sqrt(n), whatever is drawn. */
static void test_boot_mean(void) {
    PeFitStatus status;
    case_open(&c, "y = a", "y\n1\n2\n4\n7\n11\n3\n5\n9\n2\n6\n");
    fit = case_fit(&c, &status, "a", 1.0, NULL);
    stats();
    const f64 se = sqrt(96.0 / 9 / 10); /* squares about the mean 5 add up to 96 */
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, se, st.se[0]);
    const PeBootMethod methods[] = {PE_BOOT_RESIDUAL, PE_BOOT_ROW};
    for (int i = 0; i < 2; i++) {
        PeBoot *b = run(methods[i], 20000, 7);
        const PeBootResult *r = pe_boot_result(b);
        TEST_ASSERT_EQUAL_INT(20000, r->done);
        TEST_ASSERT_EQUAL_INT(20000, r->count[0]);
        TEST_ASSERT_EQUAL_INT(0, r->failed);
        TEST_ASSERT_DOUBLE_WITHIN(0.02 * se, se, r->se[0]);
        TEST_ASSERT_DOUBLE_WITHIN(0.03 * se, 0, r->bias[0]);
        for (int k = 1; k < r->count[0]; k++) TEST_ASSERT_TRUE(r->values[k - 1] <= r->values[k]);
        /* near the exact interval, but following the skew of the data */
        TEST_ASSERT_DOUBLE_WITHIN(0.3 * se, st.lo[0], r->lo[0]);
        TEST_ASSERT_DOUBLE_WITHIN(0.3 * se, st.hi[0], r->hi[0]);
        TEST_ASSERT_TRUE(r->hi[0] - 5 > 5 - r->lo[0]);
        pe_boot_free(b);
    }
    done();
}

/* Two rows per run with the same value: rows look like 24 facts, but there are only 12. */
static void test_boot_runs(void) {
    PeFitStatus status;
    char csv[1000] = "run,y\n";
    f64 sum = 0, squares = 0;
    for (int i = 0; i < 12; i++) {
        const int v = i * i % 7;
        sum += v;
        squares += v * v;
        sprintf(csv + strlen(csv), "r%d,%d\nr%d,%d\n", i, v, i, v);
    }
    case_open(&c, "y = a", csv);
    fit = case_fit(&c, &status, "a", 1.0, NULL);
    stats();
    const f64 want = sqrt((squares - sum * sum / 12) / 11 / 12);
    PeBoot *b = run(PE_BOOT_RUN, 20000, 3);
    TEST_ASSERT_DOUBLE_WITHIN(0.02 * want, want, pe_boot_result(b)->se[0]);
    pe_boot_free(b);
    b = run(PE_BOOT_ROW, 20000, 3);
    TEST_ASSERT_TRUE(pe_boot_result(b)->se[0] < 0.75 * want);
    pe_boot_free(b);
    done();
}

static void test_boot_per_run_parameters(void) {
    PeFitStatus status;
    case_open(&c, "y = a*x + b\nper_run b",
              "run,x,y\np,0,1.1\np,1,2.9\np,2,5.2\nq,0,3.0\nq,1,5.1\nq,2,6.8\nr,0,0.1\nr,1,1.8\nr,2,4.1\n");
    fit = case_fit(&c, &status, "a", 1.0, "b", 0.0, NULL);
    stats();
    PeBoot *b = run(PE_BOOT_RUN, 500, 1);
    const PeBootResult *r = pe_boot_result(b);
    TEST_ASSERT_EQUAL_INT(500, r->count[case_index(&c, "a", 0)]);
    TEST_ASSERT_EQUAL_INT(0, r->count[case_index(&c, "b", 1)]); /* one run's own value */
    TEST_ASSERT_TRUE(isnan(r->se[case_index(&c, "b", 1)]));
    TEST_ASSERT_TRUE(d.n == 1 && strstr(d.items[0].msg, "3 runs")); /* more refits would not help */
    pe_boot_free(b);
    b = run(PE_BOOT_ROW, 2000, 1);
    for (int i = 0; i < 4; i++) TEST_ASSERT_TRUE(pe_boot_result(b)->count[i] > 1500); /* no run is ever lost */
    pe_boot_free(b);
    done();
}

/* A line through x = 0, 0, 0, 1 cannot be fitted when all four rows drawn have the same x. */
static void test_boot_counts_failures(void) {
    PeFitStatus status;
    case_open(&c, "y = a*x + b", "x,y\n0,1\n0,1.2\n0,0.9\n1,3\n");
    fit = case_fit(&c, &status, "a", 1.0, "b", 0.0, NULL);
    stats();
    PeBoot *b = run(PE_BOOT_ROW, 20000, 11);
    const PeBootResult *r = pe_boot_result(b);
    const f64 lost = pow(0.75, 4) + pow(0.25, 4);
    TEST_ASSERT_DOUBLE_WITHIN(0.012, lost, r->failed / 20000.0);
    TEST_ASSERT_EQUAL_INT(20000, r->failed + r->count[0]);
    TEST_ASSERT_TRUE(d.n > 0 && strstr(d.items[0].msg, "of the refits failed"));
    pe_boot_free(b);
    done();
}

static void test_boot_same_seed_same_result(void) {
    PeFitStatus status;
    case_open(&c, "y = a*exp(-k*x) + b", "x,y\n0,5.1\n1,3.6\n2,2.4\n3,1.9\n4,1.6\n5,1.2\n6,1.3\n7,1.0\n");
    fit = case_fit(&c, &status, "a", 4.0, "k", 0.5, "b", 1.0, NULL);
    stats();
    PeBoot *whole = run(PE_BOOT_RESIDUAL, 300, 5), *bits = begin(PE_BOOT_RESIDUAL, 300, 5), *other = run(PE_BOOT_RESIDUAL, 300, 6);
    while (!pe_boot_step(bits, 1)) {}
    TEST_ASSERT_TRUE(pe_boot_summarise(bits, 0.95, &d));
    const PeBootResult *a = pe_boot_result(whole), *b = pe_boot_result(bits), *o = pe_boot_result(other);
    for (int j = 0; j < 3; j++) {
        TEST_ASSERT_EQUAL_INT(a->count[j], b->count[j]);
        TEST_ASSERT_EQUAL_MEMORY(a->values + j * 300, b->values + j * 300, (size_t)a->count[j] * sizeof(f64));
        TEST_ASSERT_TRUE(a->se[j] == b->se[j] && a->lo[j] == b->lo[j] && a->se[j] != o->se[j]);
    }
    const f64 lo = a->lo[0], hi = a->hi[0];
    TEST_ASSERT_TRUE(pe_boot_summarise(whole, 0.8, &d)); /* another level needs no new refits */
    TEST_ASSERT_TRUE(a->lo[0] > lo && a->hi[0] < hi);
    pe_boot_free(whole);
    pe_boot_free(bits);
    pe_boot_free(other);
    done();
}

/* Measurements with a small weight scatter more, and must be drawn that way. */
static void test_boot_respects_weights(void) {
    PeFitStatus status;
    case_open(&c, "y = a*x\nobjective least_squares weights w",
              "x,y,w\n1,2.01,100\n2,3.98,100\n3,6.02,100\n4,7.99,100\n5,12,1\n6,10,1\n7,15.5,1\n8,14,1\n");
    fit = case_fit(&c, &status, "a", 1.0, NULL);
    stats();
    PeBoot *b = run(PE_BOOT_RESIDUAL, 10000, 2);
    TEST_ASSERT_DOUBLE_WITHIN(0.04 * st.se[0], st.se[0], pe_boot_result(b)->se[0]);
    pe_boot_free(b);
    done();
}

static bool limits(const PeBoot *b, const char *equation, int run, f64 x, f64 ci[2], f64 pi[2]) {
    f64 *work = malloc(pe_boot_limits_work(b) * sizeof *work);
    const bool ok = pe_boot_limits(b, pe_model_find(&c.model, equation)->slot, run, &x, 0.95, ci, pi, work);
    free(work);
    return ok;
}
/* Within a share of the distance from the curve to the limit that the linearization gives. */
static void near_the_fit(const PeBoot *b, f64 x, f64 curve, f64 one) {
    const PeBandRequest r = {pe_model_find(&c.model, "y")->slot, -1, 0, &x, 0, 0, 1};
    f64 y, ci[2], pi[2], bci[2], bpi[2];
    TEST_ASSERT_TRUE(pe_band(&c.p, pe_fit_params(fit), &st, 0.95, &r, NULL, &y, ci, pi, NULL));
    TEST_ASSERT_TRUE(limits(b, "y", 0, x, bci, bpi));
    for (int k = 0; k < 2; k++) {
        TEST_ASSERT_DOUBLE_WITHIN(curve * fabs(ci[k] - y), ci[k], bci[k]);
        TEST_ASSERT_DOUBLE_WITHIN(one * fabs(pi[k] - y), pi[k], bpi[k]);
    }
}

/* A model that is one parameter has the limits of that parameter. */
static void test_boot_limits_of_a_mean(void) {
    PeFitStatus status;
    case_open(&c, "y = a", "y\n1\n2\n4\n7\n11\n3\n5\n9\n2\n6\n");
    fit = case_fit(&c, &status, "a", 1.0, NULL);
    stats();
    const PeBootMethod methods[] = {PE_BOOT_RESIDUAL, PE_BOOT_ROW};
    for (int i = 0; i < 2; i++) {
        PeBoot *b = run(methods[i], 2000, 7);
        f64 ci[2], pi[2];
        TEST_ASSERT_TRUE(limits(b, "y", 0, 0, ci, pi));
        TEST_ASSERT_TRUE(ci[0] == pe_boot_result(b)->lo[0] && ci[1] == pe_boot_result(b)->hi[0]);
        TEST_ASSERT_TRUE(pi[0] < ci[0] && ci[1] < pi[1]);
        pe_boot_free(b);
    }
    done();
}

/* Errors that are normal quantiles in a mixed order: for a line the usual formulas are exact. */
static void scattered(const char *model, PeObjective o, f64 scatter) {
    char csv[4000] = "x,y\n";
    enum { N = 60 };
    for (int i = 0; i < N; i++) {
        const f64 x = i / 6.0, m = 3 + 2 * x, p = (0.5 + (i * 37) % N) / (f64)N;
        sprintf(csv + strlen(csv), "%.12g,%.12g\n", x, pe_lik_quantile(o, p, m, scatter));
    }
    PeFitStatus status;
    case_open(&c, model, csv);
    fit = case_fit(&c, &status, "a", 1.0, "b", 1.0, NULL);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, status);
    stats();
}
static void test_boot_limits_of_a_line(void) {
    scattered("y = a*x + b", PE_NORMAL, 1);
    const PeBootMethod methods[] = {PE_BOOT_RESIDUAL, PE_BOOT_ROW, PE_BOOT_FITTED};
    for (int i = 0; i < 3; i++) {
        PeBoot *b = run(methods[i], 6000, 7);
        near_the_fit(b, 0, 0.12, 0.05);
        near_the_fit(b, 5, 0.12, 0.05);
        near_the_fit(b, 15, 0.12, 0.05); /* beyond the data */
        pe_boot_free(b);
    }
    done();
}
static void test_boot_limits_of_distributions(void) {
    const PeObjective kinds[] = {PE_LOGNORMAL, PE_GAMMA};
    for (int i = 0; i < 2; i++) {
        scattered(i ? "y = a*x + b\nobjective gamma" : "y = a*x + b\nobjective lognormal", kinds[i], i ? 8 : 0.35);
        PeBoot *b = run(PE_BOOT_FITTED, 6000, 7);
        near_the_fit(b, 1, 0.12, 0.08);
        near_the_fit(b, 9, 0.12, 0.08);
        f64 ci[2], pi[2];
        TEST_ASSERT_TRUE(limits(b, "y", 0, 0, ci, pi) && pi[0] > 0);
        pe_boot_free(b);
        done();
    }
}

/* One error of a distant kind must show in the limits for a new measurement: they are not simply normal. */
static void test_boot_limits_follow_the_errors(void) {
    PeFitStatus status;
    char csv[3000] = "y\n";
    for (int i = 0; i < 200; i++) sprintf(csv + strlen(csv), "%.10g\n", -log(((i * 37) % 200 + 0.5) / 200));
    case_open(&c, "y = a", csv);
    fit = case_fit(&c, &status, "a", 1.0, NULL);
    stats();
    PeBoot *b = run(PE_BOOT_RESIDUAL, 6000, 1);
    f64 ci[2], pi[2];
    TEST_ASSERT_TRUE(limits(b, "y", 0, 0, ci, pi)); /* the exponential: 0.025 to 3.69; a normal: -0.96 to 2.96 */
    TEST_ASSERT_TRUE(pi[0] > -0.6 && pi[1] > 3.3);
    pe_boot_free(b);
    done();
}

/* A mean must be above 0. A refit below it ranks lowest, and the limits stop at 0. */
static void test_boot_limits_near_zero(void) {
    PeFitStatus status;
    f64 ci[2], pi[2];
    case_open(&c, "y = a*x + b\nobjective gamma", "x,y\n1,1.2\n2,3.1\n3,3.4\n4,6.9\n5,6.0\n6,9.8\n7,7.9\n8,12.5\n");
    fit = case_fit(&c, &status, "a", 1.0, "b", 1.0, NULL);
    stats();
    PeBoot *b = run(PE_BOOT_FITTED, 2000, 1);
    int above = 0, at_zero = 0, none = 0;
    for (f64 x = 1; x > -1; x -= 0.05) {
        const f64 *v = pe_fit_params(fit);
        const f64 y = v[case_index(&c, "a", 0)] * x + v[case_index(&c, "b", 0)];
        if (!limits(b, "y", 0, x, ci, pi)) {
            none++;
            TEST_ASSERT_FALSE(y > 0);
            TEST_ASSERT_TRUE(isnan(ci[0]) && isnan(ci[1]) && isnan(pi[0]) && isnan(pi[1]));
            continue;
        }
        TEST_ASSERT_TRUE(y > 0 && ci[0] >= 0 && ci[0] < y && y < ci[1] && pi[0] >= 0 && pi[0] <= ci[0] && ci[1] < pi[1]);
        if (ci[0] > 0) above++;
        else at_zero++;
    }
    TEST_ASSERT_TRUE(above > 5 && at_zero > 5 && none > 5);
    pe_boot_free(b);
    done();
}

static void test_boot_limits_where_there_are_none(void) {
    PeFitStatus status;
    f64 ci[2], pi[2];
    case_open(&c, "y = g + b\ng = a*x\nper_run b",
              "run,x,y\np,0,1.1\np,1,2.9\np,2,5.2\nq,0,3.0\nq,1,5.1\nq,2,6.8\nr,0,0.1\nr,1,1.8\nr,2,4.1\n");
    fit = case_fit(&c, &status, "a", 1.0, "b", 0.0, NULL);
    stats();
    PeBoot *b = run(PE_BOOT_RUN, 500, 1);
    TEST_ASSERT_FALSE(limits(b, "y", 1, 1, ci, pi)); /* whole runs say nothing about one run's own b */
    TEST_ASSERT_TRUE(isnan(ci[0]) && isnan(ci[1]) && isnan(pi[0]) && isnan(pi[1]));
    TEST_ASSERT_TRUE(limits(b, "g", 1, 1, ci, pi));
    TEST_ASSERT_TRUE(ci[0] <= ci[1] && isnan(pi[0])); /* not measured */
    pe_boot_free(b);
    b = run(PE_BOOT_ROW, 2000, 1);
    f64 other[2];
    TEST_ASSERT_TRUE(limits(b, "y", 0, 1, other, pi) && limits(b, "y", 1, 1, ci, pi));
    TEST_ASSERT_TRUE(ci[0] > other[0] + 1); /* each run has its own */
    pe_boot_free(b);
    done();

    case_open(&c, "y = a + log(x + b)", "x,y\n0,0.1\n1,0.6\n2,1.2\n3,1.3\n4,1.7\n5,1.7\n6,2.0\n");
    fit = case_fit(&c, &status, "a", 0.0, "b", 1.0, NULL);
    stats();
    b = run(PE_BOOT_RESIDUAL, 1000, 1);
    TEST_ASSERT_TRUE(limits(b, "y", 0, 3, ci, pi));
    TEST_ASSERT_FALSE(limits(b, "y", 0, 0.01 - pe_fit_params(fit)[case_index(&c, "b", 0)], ci, pi)); /* the curve exists, but not for every refit */
    TEST_ASSERT_TRUE(isnan(ci[0]) && isnan(pi[1]));
    pe_boot_free(b);
    done();
}

static void test_boot_refuses(void) {
    PeFitStatus status;
    case_open(&c, "y = a*x + b", "x,y\n0,1\n1,3\n2,5\n3,7\n");
    fit = case_fit(&c, &status, "a", 1.0, "b", 0.0, NULL);
    stats();
    refuses(PE_BOOT_RESIDUAL, "no scatter");
    refuses(PE_BOOT_RUN, "run");
    done();
    case_open(&c, "y = a*b*x", "x,y\n1,1\n2,3\n3,2\n");
    fit = case_fit(&c, &status, "a", 1.0, "b", 1.0, NULL);
    stats();
    refuses(PE_BOOT_RESIDUAL, "tell a and b apart");
    done();
}

void suite_bootstrap(void) {
    RUN_TEST(test_boot_mean);
    RUN_TEST(test_boot_runs);
    RUN_TEST(test_boot_per_run_parameters);
    RUN_TEST(test_boot_counts_failures);
    RUN_TEST(test_boot_same_seed_same_result);
    RUN_TEST(test_boot_respects_weights);
    RUN_TEST(test_boot_limits_of_a_mean);
    RUN_TEST(test_boot_limits_of_a_line);
    RUN_TEST(test_boot_limits_of_distributions);
    RUN_TEST(test_boot_limits_follow_the_errors);
    RUN_TEST(test_boot_limits_near_zero);
    RUN_TEST(test_boot_limits_where_there_are_none);
    RUN_TEST(test_boot_refuses);
}
