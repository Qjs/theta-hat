#include "core/job.h"
#include "helpers.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static Case c;
static PeFit *fit;
static PeStats st;
static PeDiags d;
static f64 lo[8], hi[8];

static void open_case(const char *model, const char *csv, f64 b) {
    PeFitStatus status;
    case_open(&c, model, csv);
    fit = case_fit(&c, &status, "a", 1.0, "b", b, NULL);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, status);
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(fit), NULL, NULL, pe_fit_sse(fit), 0.95, &st, &d));
    for (int i = 0; i < ARRAY_LEN(lo); i++) lo[i] = -INFINITY, hi[i] = INFINITY;
}
static void close_case(void) {
    pe_stats_free(&st);
    pe_fit_free(fit);
    case_close(&c);
}
static PeBoot *begin(const PeBootOptions *o) {
    pe_diag_clear(&d);
    PeBoot *b = pe_boot_begin(&c.p, pe_fit_params(fit), lo, hi, &st, o, &d);
    TEST_ASSERT_NOT_NULL(b);
    return b;
}
static PeJob *send(const PeBootOptions *o) {
    size_t len;
    u8 *bytes = pe_job_write(&c.p, pe_fit_params(fit), lo, hi, &st, o, &len);
    TEST_ASSERT_NOT_NULL(bytes);
    PeJob *j = pe_job_read(bytes, len);
    memset(bytes, 0xee, len); /* nothing of it is used later */
    free(bytes);
    TEST_ASSERT_NOT_NULL(j);
    TEST_ASSERT_EQUAL_INT(1 + st.nfree, pe_job_stride(j));
    return j;
}

/* Several helpers that answer out of order, together with refits done here, against one alone. */
static void same_as_alone(PeBootMethod method, int helpers) {
    const PeBootOptions o = {method, 300, 5};
    PeBoot *alone = begin(&o), *b = begin(&o);
    while (!pe_boot_step(alone, 1000)) {}
    PeJob *job[4];
    f64 out[4][17 * 9];
    int from[4], n[4];
    for (int i = 0; i < helpers; i++) job[i] = send(&o);
    bool left = true;
    while (left) {
        left = false;
        for (int i = 0; i < helpers; i++) n[i] = pe_boot_claim(b, 5 + 4 * i, &from[i]);
        if (helpers < 4) pe_boot_step(b, 7);
        for (int i = helpers - 1; i >= 0; i--) {
            if (!n[i]) continue;
            left = true;
            pe_job_run(job[i], from[i], n[i], out[i]);
            TEST_ASSERT_TRUE(pe_boot_put(b, from[i], n[i], out[i], (size_t)(n[i] * pe_job_stride(job[i]))));
        }
    }
    while (!pe_boot_step(b, 100)) {}
    for (int i = 0; i < helpers; i++) pe_job_free(job[i]);
    TEST_ASSERT_TRUE(pe_boot_summarise(alone, 0.95, &d));
    TEST_ASSERT_TRUE(pe_boot_summarise(b, 0.95, &d));
    const PeBootResult *x = pe_boot_result(alone), *y = pe_boot_result(b);
    const size_t size = (size_t)x->nfree * sizeof(f64);
    TEST_ASSERT_EQUAL_INT(x->done, y->done);
    TEST_ASSERT_EQUAL_INT(x->failed, y->failed);
    TEST_ASSERT_EQUAL_INT_ARRAY(x->count, y->count, x->nfree);
    for (int i = 0; i < x->nfree; i++)
        if (x->count[i]) TEST_ASSERT_EQUAL_MEMORY(x->values + i * x->refits, y->values + i * y->refits, (size_t)x->count[i] * sizeof(f64));
    for (int i = 0; i < x->nfree; i++) TEST_ASSERT_EQUAL_INT(isnan(x->se[i]), isnan(y->se[i]));
    if (method != PE_BOOT_RUN) {
        TEST_ASSERT_EQUAL_MEMORY(x->se, y->se, size);
        TEST_ASSERT_EQUAL_MEMORY(x->lo, y->lo, size);
        f64 ci[2][2], pi[2][2], in = 1.5, *work = malloc(pe_boot_limits_work(b) * sizeof *work);
        TEST_ASSERT_TRUE(pe_boot_limits(alone, 0, 0, &in, 0.95, ci[0], pi[0], work)); /* these depend on the order of the refits */
        TEST_ASSERT_TRUE(pe_boot_limits(b, 0, 0, &in, 0.95, ci[1], pi[1], work));
        TEST_ASSERT_EQUAL_MEMORY(ci[0], ci[1], sizeof ci[0]);
        TEST_ASSERT_EQUAL_MEMORY(pi[0], pi[1], sizeof pi[0]);
        free(work);
    }
    pe_boot_free(alone);
    pe_boot_free(b);
}

static void test_job_same_for_any_number_of_helpers(void) {
    open_case("y = a*exp(-b*x)", "x,y,weight\n0,4.1,1\n0.5,3.0,2\n1,2.5,1\n1.5,1.8,1\n2,1.5,3\n3,0.7,1\n4,0.6,1\n", 0.5);
    lo[1] = 0.45; /* some refits end at a bound */
    for (int helpers = 1; helpers <= 4; helpers++) {
        same_as_alone(PE_BOOT_RESIDUAL, helpers);
        same_as_alone(PE_BOOT_ROW, helpers);
    }
    close_case();
}
static void test_job_with_runs_and_likelihood(void) {
    open_case("y = a*x + b\nper_run b", "run,x,y\np,0,1.1\np,1,2.9\np,2,5.2\nq,0,3.0\nq,1,5.1\nq,2,6.8\nr,0,0.1\nr,1,1.8\nr,2,4.1\n", 0);
    same_as_alone(PE_BOOT_RUN, 3);
    same_as_alone(PE_BOOT_ROW, 2);
    close_case();
    open_case("y = a*x + b\nobjective gamma", "x,y\n1,3.1\n2,4.7\n3,7.9\n4,8.2\n5,12.5\n6,12.1\n", 1);
    same_as_alone(PE_BOOT_FITTED, 2);
    close_case();
}
/* Refits that fail leave no gap, whoever did them. */
static void test_job_with_failed_refits(void) {
    open_case("y = a*exp(b*x)", "x,y\n0,0.4\n1,1.9\n2,-0.6\n3,2.7\n4,1.2\n", 0.2);
    const PeBootOptions o = {PE_BOOT_ROW, 300, 5};
    PeBoot *b = begin(&o);
    while (!pe_boot_step(b, 1000)) {}
    TEST_ASSERT_GREATER_THAN_INT(0, pe_boot_result(b)->failed);
    pe_boot_free(b);
    same_as_alone(PE_BOOT_ROW, 3);
    close_case();
}

static void test_job_answers_are_checked(void) {
    open_case("y = a*x + b", "x,y\n1,3.1\n2,4.9\n3,7.2\n4,8.8\n5,11.1\n", 0);
    const PeBootOptions o = {PE_BOOT_RESIDUAL, 100, 1};
    PeBoot *b = begin(&o);
    PeJob *j = send(&o);
    f64 out[30], bad;
    int from, n = pe_boot_claim(b, 10, &from);
    TEST_ASSERT_TRUE(n == 10 && from == 0);
    pe_job_run(j, 0, 10, out);
    TEST_ASSERT_FALSE(pe_boot_put(b, 0, 10, out, 29));
    TEST_ASSERT_FALSE(pe_boot_put(b, 5, 10, out, 30)); /* half of these are not claimed */
    TEST_ASSERT_FALSE(pe_boot_put(b, -1, 10, out, 30));
    TEST_ASSERT_FALSE(pe_boot_put(b, 95, 10, out, 30));
    bad = out[3], out[3] = 0.5;
    TEST_ASSERT_FALSE(pe_boot_put(b, 0, 10, out, 30));
    out[3] = bad, bad = out[4], out[4] = NAN;
    TEST_ASSERT_FALSE(pe_boot_put(b, 0, 10, out, 30));
    out[4] = bad;
    TEST_ASSERT_EQUAL_INT(0, pe_boot_result(b)->done);
    TEST_ASSERT_TRUE(pe_boot_put(b, 0, 10, out, 30));
    TEST_ASSERT_FALSE(pe_boot_put(b, 0, 10, out, 30)); /* twice */
    TEST_ASSERT_EQUAL_INT(10, pe_boot_result(b)->done);
    TEST_ASSERT_EQUAL_INT(90, pe_boot_claim(b, 1000, &from));
    TEST_ASSERT_FALSE(pe_boot_step(b, 1000)); /* all are with helpers */
    pe_boot_unclaim(b);
    TEST_ASSERT_FALSE(pe_boot_put(b, 10, 10, out, 30));
    while (!pe_boot_step(b, 1000)) {}
    TEST_ASSERT_EQUAL_INT(100, pe_boot_result(b)->done);
    pe_job_free(j);
    pe_boot_free(b);
    close_case();
}

static void test_job_damaged(void) {
    open_case("y = a*exp(-b*x)", "x,y\n0,4.1\n0.5,3.0\n1,2.5\n1.5,1.8\n2,1.5\n", 0.5);
    const PeBootOptions o = {PE_BOOT_ROW, 100, 1};
    size_t len;
    u8 *bytes = pe_job_write(&c.p, pe_fit_params(fit), lo, hi, &st, &o, &len);
    TEST_ASSERT_NOT_NULL(bytes);
    f64 out[3];
    for (size_t i = 0; i < len; i++) {
        u8 *cut = malloc(i + 1); /* its own block, so that reading past the end is noticed */
        memcpy(cut, bytes, i);
        TEST_ASSERT_NULL(pe_job_read(cut, i));
        free(cut);
        const u8 was = bytes[i];
        for (int k = 0; k < 4; k++) {
            bytes[i] = (u8)(k == 0 ? 0xff : k == 1 ? 0 : k == 2 ? was + 1 : was ^ 0x80);
            PeJob *j = pe_job_read(bytes, len);
            if (j) pe_job_run(j, 0, 1, out);
            pe_job_free(j);
        }
        bytes[i] = was;
    }
    free(bytes);
    close_case();
}

void suite_job(void) {
    RUN_TEST(test_job_same_for_any_number_of_helpers);
    RUN_TEST(test_job_with_runs_and_likelihood);
    RUN_TEST(test_job_with_failed_refits);
    RUN_TEST(test_job_answers_are_checked);
    RUN_TEST(test_job_damaged);
}
