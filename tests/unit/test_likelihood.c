#include "core/bootstrap.h"
#include "core/likelihood.h"
#include "core/stats.h"
#include "helpers.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define NEAR(rel, want, got) TEST_ASSERT_DOUBLE_WITHIN((rel) * fabs(want), want, got)
static const PeObjective ALL[] = {PE_NORMAL, PE_LOGNORMAL, PE_GAMMA};
static const char *SAMPLE = "y\n1.2\n0.7\n2.9\n4.1\n1.9\n3.3\n0.9\n2.2\n5.6\n1.4\n";

static void test_lik_special_functions(void) {
    const f64 euler = 0.57721566490153286;
    NEAR(1e-14, euler, pe_log_minus_digamma(1));
    NEAR(1e-13, log(0.5) + euler + 2 * log(2), pe_log_minus_digamma(0.5));
    NEAR(1e-13, log(10) + euler - 7129.0 / 2520, pe_log_minus_digamma(10));
    NEAR(1e-14, 0.5e-9 + 1e-18 / 12, pe_log_minus_digamma(1e9)); /* 1/(2x) + 1/(12x^2) for large x */
    NEAR(1e-14, 3.14159265358979323846 * 3.14159265358979323846 / 6, pe_trigamma(1));
    NEAR(1e-13, 3.14159265358979323846 * 3.14159265358979323846 / 2, pe_trigamma(0.5));

    NEAR(1e-13, -log(0.3), pe_gamma_quantile(0.7, 1)); /* the exponential distribution */
    NEAR(1e-12, 3.841458820694124, 2 * pe_gamma_quantile(0.95, 0.5)); /* chi-square tables */
    NEAR(1e-12, 20.483177350807388, 2 * pe_gamma_quantile(0.975, 5));
    NEAR(1e-12, 3.246972780236840, 2 * pe_gamma_quantile(0.025, 5));
    const f64 ps[] = {1e-6, 0.001, 0.025, 0.1, 0.5, 0.8, 0.975, 1 - 1e-6};
    for (f64 shape = 0.05; shape < 1e8; shape *= 1.37)
        for (int k = 0; k < ARRAY_LEN(ps); k++)
            TEST_ASSERT_DOUBLE_WITHIN(1e-9 * ps[k], ps[k], pe_gamma_below(pe_gamma_quantile(ps[k], shape), shape));
    TEST_ASSERT_TRUE(isnan(pe_gamma_quantile(0, 1)) && isnan(pe_gamma_quantile(0.5, 0)) && isnan(pe_gamma_quantile(NAN, 1)));
}

/* Densities integrate to 1, agree with the quantiles, and draws follow them. */
static void test_lik_distributions_agree(void) {
    for (int o = 0; o < 3; o++) {
        const f64 m = 3, s = ALL[o] == PE_GAMMA ? 4 : 0.5, from = pe_lik_quantile(ALL[o], 0.1, m, s), to = pe_lik_quantile(ALL[o], 0.8, m, s);
        f64 sum = 0;
        const int n = 2000; /* Simpson */
        for (int i = 0; i <= n; i++) sum += (i == 0 || i == n ? 1 : i % 2 ? 4 : 2) * pe_lik_density(ALL[o], from + (to - from) * i / n, m, s);
        NEAR(1e-9, 0.7, sum * (to - from) / n / 3);
        NEAR(1e-12, 0.1, pe_lik_below(ALL[o], from, m, s));
        NEAR(1e-12, 0.8, pe_lik_below(ALL[o], to, m, s));
        u64 random = 5;
        int below = 0;
        const int draws = 200000;
        f64 mean = 0;
        for (int i = 0; i < draws; i++) {
            const f64 y = pe_lik_draw(ALL[o], m, s, &random);
            below += y < from;
            mean += y / draws;
        }
        TEST_ASSERT_DOUBLE_WITHIN(0.003, 0.1, (f64)below / draws);
        TEST_ASSERT_DOUBLE_WITHIN(0.015, ALL[o] == PE_LOGNORMAL ? m * exp(s * s / 2) : m, mean);
    }
    u64 random = 9;
    f64 mean = 0;
    for (int i = 0; i < 200000; i++) mean += pe_lik_draw(PE_GAMMA, 2, 0.4, &random) / 200000; /* a shape below 1 */
    TEST_ASSERT_DOUBLE_WITHIN(0.03, 2, mean);
    TEST_ASSERT_TRUE(pe_lik_density(PE_GAMMA, -1, 3, 4) == 0 && pe_lik_density(PE_LOGNORMAL, 0, 3, 4) == 0);
    TEST_ASSERT_TRUE(pe_lik_below(PE_GAMMA, 0, 3, 4) == 0 && pe_lik_below(PE_LOGNORMAL, -1, 3, 4) == 0);
}

static void test_lik_residuals(void) {
    for (int o = 0; o < 3; o++)
        for (f64 y = 0.5; y < 5; y += 0.37) {
            const f64 m = 2.3, h = 1e-5;
            f64 slope;
            const f64 r = pe_lik_residual(ALL[o], y, m, &slope);
            TEST_ASSERT_TRUE((r > 0) == (y > m));
            TEST_ASSERT_DOUBLE_WITHIN(1e-8, (pe_lik_residual(ALL[o], y, m - h, NULL) - pe_lik_residual(ALL[o], y, m + h, NULL)) / (2 * h), slope);
        }
    /* close to the prediction the plain formula would lose every digit */
    f64 slope;
    const f64 u = ldexp(1, -30);
    NEAR(1e-12, u * (1 - u / 3), pe_lik_residual(PE_GAMMA, 2 * (1 + u), 2, &slope));
    NEAR(1e-8, 0.5, slope);
    TEST_ASSERT_TRUE(pe_lik_residual(PE_GAMMA, 2, 2, &slope) == 0 && slope == 0.5);
    NEAR(1e-10, pe_lik_residual(PE_GAMMA, 1.00999999, 1, NULL), pe_lik_residual(PE_GAMMA, 1.01000001, 1, NULL) - 2e-8 * 0.99335);
    TEST_ASSERT_TRUE(isnan(pe_lik_residual(PE_GAMMA, 1, 0, NULL)) && isnan(pe_lik_residual(PE_LOGNORMAL, 1, -1, NULL)));
}

/* Reference: brute-force maximisation outside this program, see the numbers' digits. */
static void test_lik_sample(void) {
    static const struct { const char *name; f64 m, s, loglik; } want[] = {
        {"normal", 2.42, 1.48512625725896, -18.1443832357}, {"lognormal", 1.98962391955288, 0.640592758122637, -16.6152282223}, {"gamma", 2.42, 2.708443664, -16.6970281698}};
    for (int o = 0; o < 3; o++) {
        char model[80];
        snprintf(model, sizeof model, "y = m\nobjective %s", want[o].name);
        Case c;
        PeFitStatus status;
        PeStats q;
        PeDiags d;
        pe_diag_clear(&d);
        case_open(&c, model, SAMPLE);
        TEST_ASSERT_EQUAL_INT(ALL[o], c.model.objective);
        PeFit *f = case_fit(&c, &status, "m", 1.0, NULL);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, status);
        TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d) && q.intervals_ok);
        NEAR(1e-9, want[o].m, pe_fit_params(f)[0]);
        NEAR(1e-8, want[o].s, q.scatter);
        NEAR(1e-10, want[o].loglik, q.loglik);
        NEAR(1e-10, 2 * 2 - 2 * want[o].loglik + 2.0 * 2 * 3 / 7, q.aicc);
        TEST_ASSERT_TRUE(q.scatter_lo < q.scatter && q.scatter < q.scatter_hi && q.scatter_se > 0);
        pe_stats_free(&q);
        pe_fit_free(f);
        case_close(&c);
    }
}

static f64 log_density(PeObjective o, f64 y, f64 m, f64 s) {
    if (o == PE_GAMMA) return s * log(s / m) + (s - 1) * log(y) - s * y / m - lgamma(s);
    const f64 z = o == PE_NORMAL ? (y - m) / s : (log(y) - log(m)) / s;
    return -z * z / 2 - log(s * sqrt(2 * 3.14159265358979323846)) - (o == PE_NORMAL ? 0 : log(y));
}

/* A curve: no small change of any value may raise the likelihood, written out here from scratch. */
static void test_lik_curve_is_at_the_top(void) {
    const char *names[] = {"normal", "lognormal", "gamma"};
    for (int o = 0; o < 3; o++) {
        char model[80];
        snprintf(model, sizeof model, "y = a*exp(-k*x)\nobjective %s", names[o]);
        Case c;
        PeFitStatus status;
        PeStats q;
        PeDiags d;
        pe_diag_clear(&d);
        case_open(&c, model, "x,y\n0,9\n1,8.1\n2,4.2\n3,4.4\n4,2\n5,2.5\n6,1.1\n7,1.3\n8,0.6\n");
        PeFit *f = case_fit(&c, &status, "a", 5.0, "k", 0.1, NULL);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, status);
        TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d));
        const f64 best[3] = {pe_fit_params(f)[case_index(&c, "a", 0)], pe_fit_params(f)[case_index(&c, "k", 0)], q.scatter};
        for (int j = -1; j < 6; j++) {
            f64 v[3] = {best[0], best[1], best[2]}, sum = 0;
            if (j >= 0) v[j / 2] *= j % 2 ? 1.0001 : 0.9999;
            for (int i = 0; i < c.data.nobs; i++) sum += log_density(ALL[o], c.data.obs_y[i], v[0] * exp(-v[1] * i), v[2]);
            if (j < 0) NEAR(1e-10, sum, q.loglik);
            else TEST_ASSERT_TRUE(sum < q.loglik);
        }
        pe_stats_free(&q);
        pe_fit_free(f);
        case_close(&c);
    }
}

/* Least squares is the normal likelihood, weights included. */
static void test_lik_of_least_squares(void) {
    Case c;
    PeFitStatus status;
    PeStats q;
    PeDiags d;
    pe_diag_clear(&d);
    case_open(&c, "y = a*x\nobjective least_squares weights w", "x,y,w\n1,2.1,4\n2,3.7,1\n3,6.4,2\n4,7.9,0.5\n5,10.4,1\n");
    PeFit *f = case_fit(&c, &status, "a", 1.0, NULL);
    TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d));
    f64 sum = 0;
    for (int i = 0; i < 5; i++)
        sum += log_density(PE_NORMAL, c.data.obs_y[i], pe_fit_params(f)[0] * (i + 1), sqrt(pe_fit_sse(f) / 5 / c.data.obs_w[i]));
    NEAR(1e-12, sum, q.loglik);
    TEST_ASSERT_TRUE(isnan(pe_aicc(-3, 4, 5)) && isfinite(pe_aicc(-3, 3, 5)));
    pe_stats_free(&q);
    pe_fit_free(f);
    case_close(&c);
}

static void refused(const char *model, const char *csv, const char *why) {
    PeTable t = {0};
    PeProgram p;
    PeModel m = {0};
    PeDataset s;
    PeDiags d;
    import_one(&t, csv);
    const char *cols[8];
    for (int i = 0; i < t.ncol; i++) cols[i] = t.names[i];
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE(pe_parse(model, strlen(model), &p, &d) && pe_model_build(&p, cols, t.ncol, &m, &d, NULL) && pe_bind(&m, &t, &s, &d));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, why), d.items[0].msg);
    pe_model_free(&m);
    pe_program_free(&p);
    pe_table_free(&t);
}

static void test_lik_refuses(void) {
    refused("y = m\nobjective gamma", "y\n1\n0\n2\n", "greater than 0");
    refused("y = m\nobjective lognormal", "y\n1\n-3\n2\n", "greater than 0");
    refused("y = m\nobjective gamma weights w", "y,w\n1,1\n2,1\n", "weights");
    refused("y = m\nz = 2*m\nobjective normal", "y,z\n1,1\n2,1\n", "one measured column");
    Case c; /* gamma stays a name anyone may use */
    case_open(&c, "y = gamma*x + normal\nobjective gamma", "x,y\n1,1\n2,2\n3,4\n");
    TEST_ASSERT_EQUAL_INT(2, c.model.nparam);
    case_close(&c);
}

/* Limits stay above 0 and lie unevenly; for the lognormal they are those of a normal fit to log(y). */
static void test_lik_bands(void) {
    Case c, l;
    PeFitStatus status;
    PeStats q, ql;
    PeDiags d;
    pe_diag_clear(&d);
    case_open(&c, "y = m\nobjective lognormal", SAMPLE);
    PeFit *f = case_fit(&c, &status, "m", 1.0, NULL);
    pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d);
    case_open(&l, "y = m", SAMPLE);
    for (int i = 0; i < l.data.nobs; i++) l.data.obs_y[i] = log(l.data.obs_y[i]);
    PeFit *g = case_fit(&l, &status, "m", 1.0, NULL);
    pe_stats_build(&l.p, pe_fit_params(g), NULL, NULL, pe_fit_sse(g), 0.95, &ql, &d);
    f64 y, ci[2], pi[2], ly, lci[2], lpi[2];
    const PeBandRequest r = {0, -1, 0, NULL, 0, 0, 1};
    TEST_ASSERT_TRUE(pe_band(&c.p, pe_fit_params(f), &q, 0.95, &r, NULL, &y, ci, pi, NULL));
    TEST_ASSERT_TRUE(pe_band(&l.p, pe_fit_params(g), &ql, 0.95, &r, NULL, &ly, lci, lpi, NULL));
    for (int k = 0; k < 2; k++) {
        NEAR(1e-9, exp(lci[k]), ci[k]);
        NEAR(1e-9, exp(lpi[k]), pi[k]);
    }
    pe_stats_free(&q);
    pe_stats_free(&ql);
    pe_fit_free(f);
    pe_fit_free(g);
    case_close(&c);
    case_close(&l);

    case_open(&c, "y = m\nobjective gamma", SAMPLE);
    f = case_fit(&c, &status, "m", 1.0, NULL);
    pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d);
    TEST_ASSERT_TRUE(pe_band(&c.p, pe_fit_params(f), &q, 0.95, &r, NULL, &y, ci, pi, NULL));
    TEST_ASSERT_TRUE(0 < pi[0] && pi[0] < ci[0] && ci[0] < y && y < ci[1] && ci[1] < pi[1] && pi[1] - y > 1.3 * (y - pi[0]));
    /* The bootstrap draws from the fitted distribution, not from residuals. */
    PeBootOptions o = {PE_BOOT_RESIDUAL, 5000, 1};
    pe_diag_clear(&d);
    TEST_ASSERT_NULL(pe_boot_begin(&c.p, pe_fit_params(f), NULL, NULL, &q, &o, &d));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "fitted distribution"), d.items[0].msg);
    o.method = PE_BOOT_FITTED;
    PeBoot *b = pe_boot_begin(&c.p, pe_fit_params(f), NULL, NULL, &q, &o, &d);
    while (!pe_boot_step(b, 1000)) {}
    TEST_ASSERT_TRUE(pe_boot_summarise(b, 0.95, &d));
    NEAR(0.04, q.se[0], pe_boot_result(b)->se[0]);
    pe_boot_free(b);
    pe_stats_free(&q);
    pe_fit_free(f);
    case_close(&c);
}

void suite_likelihood(void) {
    RUN_TEST(test_lik_special_functions);
    RUN_TEST(test_lik_distributions_agree);
    RUN_TEST(test_lik_residuals);
    RUN_TEST(test_lik_sample);
    RUN_TEST(test_lik_curve_is_at_the_top);
    RUN_TEST(test_lik_of_least_squares);
    RUN_TEST(test_lik_refuses);
    RUN_TEST(test_lik_bands);
}
