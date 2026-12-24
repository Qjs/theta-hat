/* objective least_squares weights by_column: each measured column is weighted by its own scatter. */
#include "core/bootstrap.h"
#include "core/job.h"
#include "core/stats.h"
#include "report.h"
#include "helpers.h"
#include "q_util.h"
#include "session.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NEAR(rel, want, got) TEST_ASSERT_DOUBLE_WITHIN((rel) * fabs(want), want, got)
#define BY_COLUMN "\nobjective least_squares weights by_column"
#define SHARED "p = A*exp(-k*t)\nq = c + g*A*t"

static f64 noise(int i) { return sin(i * 12.9898 + 1) + 0.7 * cos(i * 78.233); }

/* p scatters by about 0.02 and q by about 60, both times size. */
static const char *two_columns(f64 size) {
    static char csv[3000];
    strcpy(csv, "t,p,q\n");
    for (int i = 0; i < 15; i++)
        sprintf(csv + strlen(csv), "%d,%.12g,%.12g\n", i, 5 * exp(-0.3 * i) + 0.02 * noise(i), size * (900 + 300 * i + 60 * noise(i + 40)));
    return csv;
}

typedef struct {
    Case c;
    PeFit *f;
    PeFitStatus st;
    PeStats q;
    PeDiags d;
} Fitted;

/* Fits from starts of 1, then puts the weights found into the data, as the app does. */
static void fit(Fitted *r, const char *model, const char *csv) {
    f64 ones[64];
    for (int i = 0; i < 64; i++) ones[i] = 1;
    memset(r, 0, sizeof *r);
    case_open(&r->c, model, csv);
    r->f = pe_fit_begin(&r->c.p, ones, NULL, NULL, &(PeFitOptions){.max_iter = 1000}, &r->d);
    TEST_ASSERT_NOT_NULL_MESSAGE(r->f, r->d.items[0].msg);
    r->st = pe_fit_step(r->f, 1000000);
    if (r->st != PE_FIT_CONVERGED) return;
    pe_fit_weights(r->f, r->c.data.obs_w);
    TEST_ASSERT_TRUE(pe_stats_build(&r->c.p, pe_fit_params(r->f), NULL, NULL, pe_fit_sse(r->f), 0.95, &r->q, &r->d));
    TEST_ASSERT_TRUE_MESSAGE(r->q.intervals_ok, r->q.why_not);
}
static void close_fit(Fitted *r) {
    pe_stats_free(&r->q);
    pe_fit_free(r->f);
    case_close(&r->c);
}
static f64 value(const Fitted *r, const char *name) {
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, r->st);
    return pe_fit_params(r->f)[case_index(&r->c, name, 0)];
}
static f64 error(const Fitted *r, const char *name) {
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, r->st);
    return r->q.se[case_index(&r->c, name, 0)];
}

/* Twice the negative log-likelihood when each column has a standard deviation of its own, up to a constant. */
static f64 deviance(const PeProblem *p, const f64 *x) {
    f64 yhat[100], sum[2] = {0};
    int n[2] = {0};
    f64 *work = malloc(pe_predict_work(p) * sizeof *work);
    TEST_ASSERT_TRUE(pe_predict(p, x, yhat, NULL, work, NULL));
    free(work);
    for (int i = 0; i < p->s->nobs; i++) sum[p->s->obs_eq[i]] += pow(p->s->obs_y[i] - yhat[i], 2), n[p->s->obs_eq[i]]++;
    return n[0] * log(sum[0] / n[0]) + n[1] * log(sum[1] / n[1]);
}

static void test_columns_reach_the_greatest_likelihood(void) {
    Fitted r;
    fit(&r, SHARED BY_COLUMN, two_columns(1));
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, r.st);
    f64 x[4];
    memcpy(x, pe_fit_params(r.f), sizeof x);
    const f64 best = deviance(&r.c.p, x);
    for (int j = 0; j < 4; j++) { /* flat, and rising to both sides as the standard error says */
        const f64 keep = x[j], h = 0.01 * r.q.se[j];
        x[j] = keep + h;
        const f64 up = deviance(&r.c.p, x);
        x[j] = keep - h;
        const f64 down = deviance(&r.c.p, x);
        x[j] = keep;
        TEST_ASSERT_TRUE(up > best && down > best);
        TEST_ASSERT_DOUBLE_WITHIN(1e-3 * (up + down - 2 * best), 0, up - down);
    }
    /* AICc counts both scatters: n log(2 pi) + n belongs to -2 log L as well. */
    const int n = 30, k = 6;
    NEAR(1e-9, best + n * (log(2 * 3.14159265358979323846) + 1) + 2 * k + 2. * k * (k + 1) / (n - k - 1), r.q.aicc);
    TEST_ASSERT_EQUAL_INT(k, r.q.nlik);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, r.d.total, r.d.items[0].msg);
    close_fit(&r);
}

/* The point of it: the small column is heard. */
static void test_columns_help_the_shared_parameter(void) {
    Fitted plain, own;
    fit(&plain, SHARED, two_columns(1));
    fit(&own, SHARED BY_COLUMN, two_columns(1));
    TEST_ASSERT_TRUE(error(&plain, "A") > 100 * error(&own, "A"));
    TEST_ASSERT_DOUBLE_WITHIN(0.05, 5, value(&own, "A"));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 0.3, value(&own, "k"));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(plain.d.items[plain.d.n - 1].msg, "weights by_column"), plain.d.items[plain.d.n - 1].msg);
    close_fit(&plain);
    close_fit(&own);
}

/* Columns that share nothing give the fits of each alone. */
static void test_columns_that_share_nothing(void) {
    Fitted both, p, q;
    fit(&both, "p = A*exp(-k*t)\nq = c + g*t" BY_COLUMN, two_columns(1));
    fit(&p, "p = A*exp(-k*t)", two_columns(1));
    fit(&q, "q = c + g*t", two_columns(1));
    NEAR(1e-8, value(&p, "A"), value(&both, "A"));
    NEAR(1e-8, value(&p, "k"), value(&both, "k"));
    NEAR(1e-8, value(&q, "c"), value(&both, "c"));
    NEAR(1e-8, value(&q, "g"), value(&both, "g"));
    /* n - 2 of 15 degrees of freedom for each, and 26 of 30 together: the same share */
    NEAR(1e-6, error(&p, "k"), error(&both, "k"));
    NEAR(1e-6, error(&q, "g"), error(&both, "g"));
    const int ep = pe_model_find(&both.c.model, "p")->slot, eq = pe_model_find(&both.c.model, "q")->slot;
    NEAR(1e-6, sqrt(p.q.s2), pe_column_sd(&both.c.p, &both.q, ep));
    NEAR(1e-6, sqrt(q.q.s2), pe_column_sd(&both.c.p, &both.q, eq));
    /* and so are the prediction bands, each in its own units (but t has 26 degrees of freedom) */
    f64 held[1] = {0}, y, pi[2], alone[2];
    TEST_ASSERT_TRUE(pe_band(&both.c.p, pe_fit_params(both.f), &both.q, 0.95, &(PeBandRequest){eq, 0, 0, held, 6, 6, 1}, NULL, &y, NULL, pi, NULL));
    TEST_ASSERT_TRUE(pe_band(&q.c.p, pe_fit_params(q.f), &q.q, 0.95, &(PeBandRequest){0, 0, 0, held, 6, 6, 1}, NULL, &y, NULL, alone, NULL));
    NEAR(1e-6, (alone[1] - alone[0]) / pe_t_quantile(0.975, 13), (pi[1] - pi[0]) / pe_t_quantile(0.975, 26));
    close_fit(&both);
    close_fit(&p);
    close_fit(&q);
}

static void test_columns_do_not_care_about_units(void) {
    Fitted a, b;
    fit(&a, SHARED BY_COLUMN, two_columns(1));
    fit(&b, "p = A*exp(-k*t)\nq = 0.001*(c + g*A*t)" BY_COLUMN, two_columns(0.001));
    const char *names[] = {"A", "k", "c", "g"};
    for (int i = 0; i < ARRAY_LEN(names); i++) {
        NEAR(1e-7, value(&a, names[i]), value(&b, names[i]));
        NEAR(1e-6, error(&a, names[i]), error(&b, names[i]));
    }
    close_fit(&a);
    close_fit(&b);
}

static void test_one_column_changes_nothing(void) {
    Fitted a, b;
    fit(&a, "p = A*exp(-k*t)", two_columns(1));
    fit(&b, "p = A*exp(-k*t)" BY_COLUMN, two_columns(1));
    NEAR(1e-9, value(&a, "k"), value(&b, "k"));
    NEAR(1e-7, error(&a, "k"), error(&b, "k"));
    NEAR(1e-9, a.q.aicc, b.q.aicc);
    close_fit(&a);
    close_fit(&b);
}

static void test_columns_without_scatter(void) {
    Fitted r;
    char csv[1000] = "t,p,q\n"; /* p lies on its line exactly, so its weight would grow without end */
    for (int i = 0; i < 8; i++) sprintf(csv + strlen(csv), "%d,%d,%.6f\n", i, 2 * i + 1, 7. * i + noise(i));
    fit(&r, "p = a*t + b\nq = c*t" BY_COLUMN, csv);
    TEST_ASSERT_EQUAL_INT(PE_FIT_NO_SCATTER, r.st);
    TEST_ASSERT_EQUAL_STRING("p", pe_equation_name(&r.c.model, r.c.data.obs_eq[pe_fit_bad_obs(r.f)]));
    close_fit(&r);

    Case c; /* two values say nothing about a scatter */
    PeDiags d;
    pe_diag_clear(&d);
    case_open(&c, "p = a*t\nq = c*t" BY_COLUMN, "t,p,q\n1,1,2\n2,2.1,4\n3,,6.1\n4,,7.9\n");
    TEST_ASSERT_NULL(pe_fit_begin(&c.p, (const f64[]){1, 1}, NULL, NULL, NULL, &d));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "p has 2 measured values"), d.items[0].msg);
    case_close(&c);
}

static void test_columns_bootstrap(void) {
    Fitted r;
    fit(&r, SHARED BY_COLUMN, two_columns(1));
    const PeBootMethod ways[] = {PE_BOOT_RESIDUAL, PE_BOOT_ROW};
    for (int w = 0; w < ARRAY_LEN(ways); w++) {
        const PeBootOptions o = {ways[w], 1000, 5};
        PeBoot *b = pe_boot_begin(&r.c.p, pe_fit_params(r.f), NULL, NULL, &r.q, &o, &r.d);
        TEST_ASSERT_NOT_NULL_MESSAGE(b, r.d.n ? r.d.items[0].msg : "");
        while (!pe_boot_step(b, 1000)) {}
        TEST_ASSERT_TRUE(pe_boot_summarise(b, 0.95, &r.d));
        const PeBootResult *q = pe_boot_result(b);
        TEST_ASSERT_LESS_THAN_INT(10, q->failed);
        if (ways[w] == PE_BOOT_RESIDUAL) {
            for (int j = 0; j < 4; j++) TEST_ASSERT_DOUBLE_WITHIN(0.1 * r.q.se[j], r.q.se[j], q->se[j]);
        } else { /* only p tells A and k here, so drawing the same rows of p alone gives the same */
            Fitted alone;
            fit(&alone, "p = A*exp(-k*t)", two_columns(1));
            PeBoot *one = pe_boot_begin(&alone.c.p, pe_fit_params(alone.f), NULL, NULL, &alone.q, &o, &alone.d);
            while (!pe_boot_step(one, 1000)) {}
            TEST_ASSERT_TRUE(pe_boot_summarise(one, 0.95, &alone.d));
            const char *names[] = {"A", "k"};
            for (int i = 0; i < 2; i++) /* each allows for its own degrees of freedom, 13 and 26 */
                NEAR(0.02, pe_boot_result(one)->se[case_index(&alone.c, names[i], 0)] / sqrt(15. / 13), q->se[case_index(&r.c, names[i], 0)] / sqrt(30. / 26));
            pe_boot_free(one);
            close_fit(&alone);
        }
        f64 *work = malloc(pe_boot_limits_work(b) * sizeof *work), held[1] = {6}, ci[2], pi[2], y, want[2];
        const int eqs[] = {pe_model_find(&r.c.model, "p")->slot, pe_model_find(&r.c.model, "q")->slot};
        for (int e = 0; e < 2; e++) { /* prediction limits in the units of each column */
            TEST_ASSERT_TRUE(pe_boot_limits(b, eqs[e], 0, held, 0.95, ci, pi, work));
            TEST_ASSERT_TRUE(pe_band(&r.c.p, pe_fit_params(r.f), &r.q, 0.95, &(PeBandRequest){eqs[e], 0, 0, held, 6, 6, 1}, NULL, &y, NULL, want, NULL));
            TEST_ASSERT_DOUBLE_WITHIN(0.3 * (want[1] - want[0]), want[1] - want[0], pi[1] - pi[0]);
        }
        free(work);

        /* a helper with its own memory does the same refits */
        size_t len;
        u8 *bytes = pe_job_write(&r.c.p, pe_fit_params(r.f), NULL, NULL, &r.q, &o, &len);
        PeJob *job = pe_job_read(bytes, len);
        TEST_ASSERT_NOT_NULL(job);
        f64 out[5 * 5];
        PeBoot *again = pe_boot_begin(&r.c.p, pe_fit_params(r.f), NULL, NULL, &r.q, &o, &r.d);
        f64 mine[5];
        pe_job_run(job, 10, 5, out);
        for (int k = 0; k < 5; k++) {
            mine[0] = pe_boot_refit(again, 10 + k, mine + 1);
            TEST_ASSERT_EQUAL_MEMORY(mine, out + 5 * k, sizeof mine);
        }
        pe_boot_free(again);
        pe_job_free(job);
        free(bytes);
        pe_boot_free(b);
    }
    close_fit(&r);
}

/* ---- in the app ---- */

static PeSession *session(const char *model) {
    PeSession *s = pe_session_new();
    PeRawTable raw;
    PeDiags d;
    const char *name = "data.csv", *csv = two_columns(1);
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE(pe_csv_read(csv, strlen(csv), name, &(PeCsvOptions){0, false, false}, &raw, &d));
    TEST_ASSERT_TRUE(pe_session_import(s, &raw, &name, 1, &(PeImportOptions){false, false}, &d));
    pe_raw_free(&raw);
    pe_session_set_text(s, model);
    for (int i = 0; i < pe_session_nparam(s); i++) pe_session_param(s, i)->start = 1;
    pe_session_params_changed(s, false);
    return s;
}
static PeView run(PeSession *s, int steps) {
    PeView v;
    TEST_ASSERT_TRUE(pe_session_fit(s, &(PeFitOptions){.max_iter = steps}));
    do pe_session_tick(s, 100), pe_session_view(s, &v);
    while (v.fit_status == PE_FIT_RUNNING);
    return v;
}

static void test_session_by_column(void) {
    PeSession *s = session(SHARED BY_COLUMN);
    PeView v = run(s, 0);
    TEST_ASSERT_EQUAL_INT_MESSAGE(PE_FIT_CONVERGED, v.fit_status, v.note);
    const f64 first = v.params[0];
    const char *shown[] = {"Residual standard deviation of p: 0.0", "Residual standard deviation of q: ", "95% PI"};
    char *text = pe_report(s, true, 10);
    for (int i = 0; i < ARRAY_LEN(shown); i++) TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, shown[i]), text);
    free(text);
    v = run(s, 0); /* a second fit begins anew, not from the weights of the first */
    TEST_ASSERT_TRUE(v.params[0] == first);

    /* Both ways of weighting can be compared, and by_column wins here. */
    pe_session_set_text(s, SHARED);
    v = run(s, 1000); /* a hard one, as q drowns p */
    TEST_ASSERT_EQUAL_INT(2, v.compared->n);
    TEST_ASSERT_TRUE(v.compared->fit[0].by_column && !v.compared->fit[1].by_column);
    TEST_ASSERT_TRUE(v.compared->fit[1].behind > 10);
    text = pe_report(s, true, 0);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, "least_squares by_column"), text);
    free(text);
    pe_session_free(s);
}

void suite_columns(void) {
    RUN_TEST(test_columns_reach_the_greatest_likelihood);
    RUN_TEST(test_columns_help_the_shared_parameter);
    RUN_TEST(test_columns_that_share_nothing);
    RUN_TEST(test_columns_do_not_care_about_units);
    RUN_TEST(test_one_column_changes_nothing);
    RUN_TEST(test_columns_without_scatter);
    RUN_TEST(test_columns_bootstrap);
    RUN_TEST(test_session_by_column);
}
