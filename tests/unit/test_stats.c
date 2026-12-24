#include "core/stats.h"
#include "helpers.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define NEAR(rel, want, got) TEST_ASSERT_DOUBLE_WITHIN((rel) * fabs(want), want, got)

static void test_t_quantiles(void) {
    TEST_ASSERT_DOUBLE_WITHIN(1e-8, 12.7062047362, pe_t_quantile(0.975, 1));
    TEST_ASSERT_DOUBLE_WITHIN(1e-8, 2.2281388520, pe_t_quantile(0.975, 10));
    TEST_ASSERT_DOUBLE_WITHIN(1e-8, 2.0422724563, pe_t_quantile(0.975, 30));
    TEST_ASSERT_DOUBLE_WITHIN(1e-8, -2.0422724563, pe_t_quantile(0.025, 30));
    /* Closed forms: df 1 is tan, df 2 is algebraic; far tails and large df */
    NEAR(1e-9, tan(3.14159265358979323846 * 0.4995), pe_t_quantile(0.9995, 1));
    const f64 p = 0.999;
    NEAR(1e-9, (2 * p - 1) / sqrt(2 * p * (1 - p)), pe_t_quantile(p, 2));
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, 1.9599639845, pe_t_quantile(0.975, 1e8));
    TEST_ASSERT_TRUE(pe_t_quantile(0.5, 5) == 0);
    TEST_ASSERT_TRUE(isnan(pe_t_quantile(1, 5)) && isnan(pe_t_quantile(0.9, 0)));
}

static void line_against_textbook(const f64 *w) {
    const f64 x[6] = {0, 1, 2, 4, 7, 9}, y[6] = {1.1, 2.9, 5.2, 8.7, 15.4, 18.8};
    char csv[400] = "x,y,w\n";
    f64 W = 0, mx = 0, my = 0, sxx = 0, sxy = 0, sse = 0;
    for (int i = 0; i < 6; i++) {
        sprintf(csv + strlen(csv), "%g,%g,%g\n", x[i], y[i], w[i]);
        W += w[i], mx += w[i] * x[i], my += w[i] * y[i];
    }
    mx /= W, my /= W;
    for (int i = 0; i < 6; i++) sxx += w[i] * (x[i] - mx) * (x[i] - mx), sxy += w[i] * (x[i] - mx) * (y[i] - my);
    const f64 slope = sxy / sxx, icpt = my - slope * mx;
    for (int i = 0; i < 6; i++) sse += w[i] * pow(y[i] - icpt - slope * x[i], 2);
    const f64 s = sqrt(sse / 4), t = 2.7764451052; /* 0.975 quantile, 4 degrees of freedom */

    Case c;
    PeFitStatus st;
    PeStats q;
    PeDiags d;
    pe_diag_clear(&d);
    case_open(&c, "y = a*x + b\nobjective least_squares weights w", csv);
    PeFit *f = case_fit(&c, &st, "a", 1.0, "b", 0.0, NULL);
    TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d));
    TEST_ASSERT_TRUE_MESSAGE(q.intervals_ok, q.why_not);
    TEST_ASSERT_EQUAL_INT(0, d.total);
    TEST_ASSERT_EQUAL_DOUBLE(4, q.df);
    const int a = case_index(&c, "a", 0), b = case_index(&c, "b", 0);
    const f64 se_a = s / sqrt(sxx), se_b = s * sqrt(1 / W + mx * mx / sxx);
    NEAR(1e-10, se_a, q.se[a]);
    NEAR(1e-10, se_b, q.se[b]);
    NEAR(1e-10, -mx * s * s / sxx, q.cov[a * 2 + b]);
    NEAR(1e-10, -mx * s * s / sxx / se_a / se_b, q.corr[b * 2 + a]);
    NEAR(1e-9, slope + t * se_a, q.hi[a]);
    NEAR(1e-9, slope - t * se_a, q.lo[a]);

    f64 held[1] = {0}, gx[5], gy[5], ci[10], pi[10], sens[10];
    const PeBandRequest r = {0, 0, 0, held, -2, 10, 5};
    TEST_ASSERT_TRUE(pe_band(&c.p, pe_fit_params(f), &q, 0.95, &r, gx, gy, ci, pi, sens));
    const f64 tq = pe_t_quantile(0.975, 4);
    for (int i = 0; i < 5; i++) {
        const f64 at = -2 + 3 * i, h = 1 / W + (at - mx) * (at - mx) / sxx;
        TEST_ASSERT_DOUBLE_WITHIN(1e-12, at, gx[i]);
        TEST_ASSERT_DOUBLE_WITHIN(1e-10, icpt + slope * at, gy[i]);
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, gy[i] - tq * s * sqrt(h), ci[2 * i]);
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, gy[i] + tq * s * sqrt(h), ci[2 * i + 1]);
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, gy[i] - tq * s * sqrt(1 + h), pi[2 * i]);
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, gy[i] + tq * s * sqrt(1 + h), pi[2 * i + 1]);
        TEST_ASSERT_DOUBLE_WITHIN(1e-10, slope * at, sens[2 * i + a]);
    }
    pe_stats_free(&q);
    pe_fit_free(f);
    case_close(&c);
}

static void test_stats_line(void) {
    line_against_textbook((const f64[]){1, 1, 1, 1, 1, 1});
    line_against_textbook((const f64[]){1, 4, 0.5, 2, 1, 3});
}

static void test_stats_nist(void) {
    for (int i = 0; i < 10; i++) {
        Nist n;
        nist_read(NIST[i].name, &n);
        Case c;
        case_open(&c, NIST[i].model, n.csv);
        PeFitStatus st;
        PeStats q;
        PeDiags d;
        pe_diag_clear(&d);
        PeFit *f = nist_fit(&c, &n, NIST[i].start, &st);
        TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d));
        TEST_ASSERT_TRUE_MESSAGE(q.intervals_ok, q.why_not);
        for (int k = 0; k < n.np; k++) {
            char b[4];
            snprintf(b, sizeof b, "b%d", k + 1);
            TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-5 * n.sd[k], n.sd[k], q.se[case_index(&c, b, 0)], NIST[i].name);
        }
        pe_stats_free(&q);
        pe_fit_free(f);
        case_close(&c);
    }
}

/* Statistics at given parameters, in slot order by name: a, b, c, ... */
static void at(const char *model, const char *csv, const f64 *free, const f64 *lo, const f64 *hi, PeStats *q,
               PeDiags *d) {
    Case c;
    case_open(&c, model, csv);
    pe_diag_clear(d);
    TEST_ASSERT_TRUE(pe_stats_build(&c.p, free, lo, hi, 0.5, 0.95, q, d));
    case_close(&c);
}

static void test_stats_name_the_unidentifiable(void) {
    PeStats q;
    PeDiags d;
    const char *csv = "x,y\n1,2\n2,4.1\n3,5.9\n4,8.2\n5,9.9\n";
    at("y = a*b*x + c", csv, (const f64[]){1, 2, 0.5}, NULL, NULL, &q, &d);
    TEST_ASSERT_FALSE(q.intervals_ok);
    TEST_ASSERT_EQUAL_INT(2, q.rank);
    TEST_ASSERT_EQUAL_DOUBLE(3, q.df);
    TEST_ASSERT_NULL(q.se);
    TEST_ASSERT_EQUAL_INT(1, d.total);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "a and b"), d.items[0].msg);
    TEST_ASSERT_NULL_MESSAGE(strstr(d.items[0].msg, "c apart"), d.items[0].msg);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(q.why_not, "a and b"), q.why_not);
    pe_stats_free(&q);

    at("y = a*exp(-b*x) + c", csv, (const f64[]){0, 1, 5}, NULL, NULL, &q, &d);
    TEST_ASSERT_FALSE(q.intervals_ok);
    TEST_ASSERT_EQUAL_INT(1, d.total);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "b has no effect"), d.items[0].msg);
    pe_stats_free(&q);
}

static void test_stats_no_interval_cases(void) {
    PeStats q;
    PeDiags d;
    at("y = a*x + b", "x,y\n1,2\n2,4\n3,5\n", (const f64[]){1.5, 1}, (const f64[]){0, -INFINITY},
       (const f64[]){1.5, INFINITY}, &q, &d);
    TEST_ASSERT_FALSE(q.intervals_ok);
    TEST_ASSERT_EQUAL_STRING("a is at its upper bound, so its uncertainty cannot be estimated this way.", q.why_not);
    pe_stats_free(&q);
    at("y = a*x + b", "x,y\n1,2\n2,4\n", (const f64[]){2, 0}, NULL, NULL, &q, &d);
    TEST_ASSERT_FALSE(q.intervals_ok);
    TEST_ASSERT_TRUE(isnan(q.s2));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(q.why_not, "as many parameters as measurements"), q.why_not);

    Case c;
    case_open(&c, "y = a*x + b", "x,y\n1,2\n2,4\n");
    f64 held[1] = {0}, y[3], ci[6], pi[6];
    const PeBandRequest r = {0, 0, 0, held, 0, 2, 3};
    TEST_ASSERT_TRUE(pe_band(&c.p, (const f64[]){2, 0}, &q, 0.95, &r, NULL, y, ci, pi, NULL));
    TEST_ASSERT_DOUBLE_WITHIN(1e-12, 4, y[2]);
    TEST_ASSERT_TRUE(isnan(ci[0]) && isnan(pi[5]));
    TEST_ASSERT_FALSE(pe_band(&c.p, (const f64[]){2, 0}, &q, 0.95, &(PeBandRequest){1, 0, 0, held, 0, 2, 3}, NULL, y, NULL,
                              NULL, NULL));
    pe_stats_free(&q);
    case_close(&c);
}

static void test_stats_warns_when_nearly_unidentifiable(void) {
    PeStats q;
    PeDiags d;
    at("y = a*x + b*(x + 0.00000001*x^2) + c", "x,y\n1,2\n2,4.1\n3,5.9\n4,8.2\n5,9.9\n", (const f64[]){1, 1, 0}, NULL, NULL,
       &q, &d);
    TEST_ASSERT_TRUE_MESSAGE(q.intervals_ok, q.why_not);
    TEST_ASSERT_GREATER_THAN_DOUBLE(1e6, q.cond);
    TEST_ASSERT_EQUAL_INT(1, d.total);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "a and b"), d.items[0].msg);
    pe_stats_free(&q);
}

/* Repeatable errors with standard deviation of about 0.025. */
static f64 error_at(int i) { return 0.03 * sin(i * 12.9898 + 1) + 0.02 * cos(i * 78.233); }

/* Fits from starts of 1 and collects the warnings in one text. */
static char said[4000];
static void warned(const char *model, const char *csv) {
    Case c;
    PeFitStatus st;
    PeStats q;
    PeDiags d;
    pe_diag_clear(&d);
    case_open(&c, model, csv);
    f64 ones[64];
    for (int i = 0; i < 64; i++) ones[i] = 1;
    PeFit *f = pe_fit_begin(&c.p, ones, NULL, NULL, NULL, &d);
    TEST_ASSERT_NOT_NULL(f);
    st = pe_fit_step(f, 1000000);
    TEST_ASSERT_TRUE_MESSAGE(st == PE_FIT_CONVERGED || st == PE_FIT_RANK_DEFICIENT, model);
    TEST_ASSERT_TRUE(pe_stats_build(&c.p, pe_fit_params(f), NULL, NULL, pe_fit_sse(f), 0.95, &q, &d));
    said[0] = 0;
    for (int i = 0; i < d.n; i++) {
        strcat(said, d.items[i].msg);
        strcat(said, "\n");
    }
    pe_stats_free(&q);
    pe_fit_free(f);
    case_close(&c);
}
#define SAYS(text) TEST_ASSERT_NOT_NULL_MESSAGE(strstr(said, text), said)

static void test_stats_name_the_weakly_determined(void) {
    char csv[2000] = "x,y\n";
    for (int i = 0; i < 10; i++) /* a decay that is followed for a fifth of its time constant */
        sprintf(csv + strlen(csv), "%g,%.6f\n", 0.05 * i, 4 * exp(-0.5 * 0.05 * i) + 1 + error_at(i));
    warned("y = A*exp(-k*x) + B", csv);
    SAYS("determines A, k and B only weakly");

    strcpy(csv, "s,v\n"); /* only far above K, where the curve is flat */
    for (int i = 0; i < 10; i++) sprintf(csv + strlen(csv), "%d,%.6f\n", 200 + 20 * i, 10 * (200 + 20 * i) / (205. + 20 * i) + error_at(i));
    warned("v = V*s/(K + s)", csv);
    SAYS("determines K only weakly");
}

static void test_stats_name_the_input_at_fault(void) {
    const char *model = "y = b - t*(c + g*(T - 60))";
    char still[1000] = "t,T,y\n", narrow[1000] = "t,T,y\n", together[1000] = "u,v,y\n", by_run[1000] = "run,t,T,y\n";
    for (int i = 0; i < 12; i++) {
        sprintf(still + strlen(still), "%d,58,%.6f\n", i, 8 - i / 3.2 + error_at(i));
        sprintf(narrow + strlen(narrow), "%d,%g,%.6f\n", i, 60 + i % 2 * 0.1, 8 - i / 2. + error_at(i));
        sprintf(together + strlen(together), "%d,%d,%.6f\n", i, 2 * i + 1, 3. * i + error_at(i));
        sprintf(by_run + strlen(by_run), "r%d,%d,%d,%.6f\n", i % 3, i / 3, 50 + i % 3, 2. * (i / 3) + i % 3 + error_at(i));
    }
    warned(model, still);
    SAYS("T is 58 in every row");
    warned(model, narrow);
    SAYS("determines g only weakly");
    SAYS("T only runs from 60 to 60.1");
    warned("y = p*u + q*v + r", together);
    SAYS("u and v change in step");
    warned("y = a + b*t + c*T\nper_run a", by_run);
    SAYS("T does not change within a run");
}

static void test_stats_do_not_cry_wolf(void) {
    char csv[2000] = "x,u,y\n";
    for (int i = 0; i < 12; i++) /* the true intercept is 0, and u never changes: neither does harm */
        sprintf(csv + strlen(csv), "%d,7,%.6f\n", i, 2. * i + error_at(i));
    warned("y = a*x*u + b", csv);
    TEST_ASSERT_EQUAL_STRING("", said);
}

static void test_stats_warn_when_a_column_drowns(void) {
    char far[2000] = "t,p,q\n", near[2000] = "t,p,q\n";
    for (int i = 0; i < 12; i++) {
        sprintf(far + strlen(far), "%d,%.6f,%.6f\n", i, 5 * exp(-0.3 * i) + error_at(i), 900 + 300 * i + 3000 * error_at(i + 40));
        sprintf(near + strlen(near), "%d,%.6f,%.6f\n", i, 5 * exp(-0.3 * i) + error_at(i), 9 + 3 * i + 2 * error_at(i + 40));
    }
    warned("p = A*exp(-k*t)\nq = c + g*t", far);
    SAYS("q scatters about");
    SAYS("p hardly counts");
    warned("p = A*exp(-k*t)\nq = c + g*t", near);
    TEST_ASSERT_EQUAL_STRING("", said);
}

static void test_stats_sensitivities(void) {
    Case c;
    case_open(&c, "y = A*exp(-k*x*g)\ng = 1 + m*u\nper_run A", "run,x,u,y\nr1,0,1,2\nr1,1,1,1\nr2,0,2,3\nr2,2,2,1\nr2,3,2,1\n");
    const int n = pe_problem_nfree(&c.p), A2 = case_index(&c, "A", 1), y_eq = pe_model_find(&c.model, "y")->slot;
    f64 p[4], held[2], y[4], sens[16], up[4], down[4], ci[8], pi[8];
    TEST_ASSERT_EQUAL_INT(4, n);
    p[case_index(&c, "A", 0)] = 2, p[A2] = 3, p[case_index(&c, "k", 0)] = 0.4, p[case_index(&c, "m", 0)] = 0.3;
    const int x_in = pe_model_find(&c.model, "x")->slot, u_in = pe_model_find(&c.model, "u")->slot;
    held[x_in] = NAN, held[u_in] = 2;
    const PeBandRequest r = {y_eq, x_in, 1, held, 0.5, 3, 4};
    TEST_ASSERT_TRUE(pe_band(&c.p, p, NULL, 0.95, &r, NULL, y, NULL, NULL, sens));
    for (int j = 0; j < n; j++) {
        const f64 keep = p[j], h = 1e-5 * keep;
        p[j] = keep + h;
        pe_band(&c.p, p, NULL, 0.95, &r, NULL, up, NULL, NULL, NULL);
        p[j] = keep - h;
        pe_band(&c.p, p, NULL, 0.95, &r, NULL, down, NULL, NULL, NULL);
        p[j] = keep;
        for (int i = 0; i < 4; i++) TEST_ASSERT_DOUBLE_WITHIN(1e-6 * fabs(y[i]), keep * (up[i] - down[i]) / (2 * h), sens[i * n + j]);
    }
    TEST_ASSERT_TRUE(sens[case_index(&c, "A", 0)] == 0);

    /* g is worked out, not measured: a confidence band but no prediction band. */
    PeStats q;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE(pe_stats_build(&c.p, p, NULL, NULL, 0.1, 0.95, &q, &d));
    TEST_ASSERT_TRUE_MESSAGE(q.intervals_ok, q.why_not);
    const PeBandRequest g = {pe_model_find(&c.model, "g")->slot, u_in, 0, (const f64[]){1, 1}, 1, 2, 4};
    TEST_ASSERT_TRUE(pe_band(&c.p, p, &q, 0.95, &g, NULL, NULL, ci, pi, NULL));
    TEST_ASSERT_TRUE(ci[1] > ci[0] && isnan(pi[0]));
    pe_stats_free(&q);
    case_close(&c);
}

void suite_stats(void) {
    RUN_TEST(test_t_quantiles);
    RUN_TEST(test_stats_line);
    RUN_TEST(test_stats_nist);
    RUN_TEST(test_stats_name_the_unidentifiable);
    RUN_TEST(test_stats_no_interval_cases);
    RUN_TEST(test_stats_warns_when_nearly_unidentifiable);
    RUN_TEST(test_stats_name_the_weakly_determined);
    RUN_TEST(test_stats_name_the_input_at_fault);
    RUN_TEST(test_stats_do_not_cry_wolf);
    RUN_TEST(test_stats_warn_when_a_column_drowns);
    RUN_TEST(test_stats_sensitivities);
}
