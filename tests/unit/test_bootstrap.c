#include "core/bootstrap.h"
#include "helpers.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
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
    RUN_TEST(test_boot_refuses);
}
