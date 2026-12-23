#include "helpers.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static double got(const Case *c, const PeFit *f, const char *name, int run) { return pe_fit_params(f)[case_index(c, name, run)]; }

static void test_fit_line(void) {
    Case c;
    PeFitStatus st;
    case_open(&c, "y = a*x + b", "x,y\n0,1\n1,3\n2,5\n");
    PeFit *f = case_fit(&c, &st, "a", 1.0, "b", 0.0, NULL);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, st);
    TEST_ASSERT_DOUBLE_WITHIN(1e-10, 2, got(&c, f, "a", 0));
    TEST_ASSERT_DOUBLE_WITHIN(1e-10, 1, got(&c, f, "b", 0));
    TEST_ASSERT_LESS_THAN_DOUBLE(1e-18, pe_fit_sse(f));
    pe_fit_free(f);
    case_close(&c);
}

static void test_fit_decay(void) {
    Case c;
    PeFitStatus st;
    case_open(&c, "y = a*exp(-k*(x-x0)) + b\nfixed x0 = 0", "x,y\n0,5\n1,3\n2,2\n3,1.5\n");
    PeFit *f = case_fit(&c, &st, "a", 1.0, "b", 0.0, "k", 0.1, NULL);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, st);
    TEST_ASSERT_DOUBLE_WITHIN(1e-8, 4, got(&c, f, "a", 0));
    TEST_ASSERT_DOUBLE_WITHIN(1e-8, 1, got(&c, f, "b", 0));
    TEST_ASSERT_DOUBLE_WITHIN(1e-8, log(2), got(&c, f, "k", 0));
    pe_fit_free(f);
    case_close(&c);
}

static void test_fit_per_run_parameters(void) {
    char csv[2000] = "run,x,y\n";
    const double A[3] = {2, 5, 9};
    for (int i = 0; i < 18; i++) /* runs interleaved */
        sprintf(csv + strlen(csv), "r%d,%d,%.17g\n", i % 3, i / 3, A[i % 3] * exp(-0.4 * (i / 3)));
    Case c;
    PeFitStatus st;
    case_open(&c, "y = A*exp(-k*x)\nper_run A", csv);
    TEST_ASSERT_EQUAL_INT(4, pe_problem_nfree(&c.p));
    PeFit *f = case_fit(&c, &st, "A", 1.0, "k", 0.1, NULL);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, st);
    for (int r = 0; r < 3; r++) TEST_ASSERT_DOUBLE_WITHIN(1e-8, A[r], got(&c, f, "A", r));
    TEST_ASSERT_DOUBLE_WITHIN(1e-8, 0.4, got(&c, f, "k", 0));
    char name[80];
    pe_problem_free_name(&c.p, case_index(&c, "A", 1), name, sizeof name);
    TEST_ASSERT_EQUAL_STRING("A [r1]", name);

    double yhat[18], jac[18 * 4], work[200];
    int bad;
    TEST_ASSERT_LESS_OR_EQUAL_size_t(200, pe_predict_work(&c.p));
    TEST_ASSERT_TRUE(pe_predict(&c.p, pe_fit_params(f), yhat, jac, work, &bad));
    for (int i = 0; i < 18; i++)
        for (int r = 0; r < 3; r++)
            if (r != i % 3) TEST_ASSERT_TRUE(jac[i * 4 + case_index(&c, "A", r)] == 0);
    pe_fit_free(f);
    case_close(&c);
}

static void test_fit_weights(void) {
    Case one, two;
    PeFitStatus st;
    case_open(&one, "y = a*x + b\nobjective least_squares weights w", "x,y,w\n0,1,1\n1,4,2\n2,4,1\n3,9,1\n");
    case_open(&two, "y = a*x + b", "x,y\n0,1\n1,4\n1,4\n2,4\n3,9\n");
    PeFit *f = case_fit(&one, &st, "a", 1.0, "b", 0.0, NULL), *g = case_fit(&two, &st, "a", 1.0, "b", 0.0, NULL);
    TEST_ASSERT_DOUBLE_WITHIN(1e-10, got(&two, g, "a", 0), got(&one, f, "a", 0));
    TEST_ASSERT_DOUBLE_WITHIN(1e-10, got(&two, g, "b", 0), got(&one, f, "b", 0));
    TEST_ASSERT_DOUBLE_WITHIN(1e-10, pe_fit_sse(g), pe_fit_sse(f));
    pe_fit_free(f);
    pe_fit_free(g);
    case_close(&one);
    case_close(&two);
}

static void test_fit_bounds(void) {
    Case c;
    case_open(&c, "y = a*x + b", "x,y\n0,1\n1,3\n2,5\n3,7\n");
    const int a = case_index(&c, "a", 0), b = case_index(&c, "b", 0);
    double start[2], lo[2], hi[2];
    start[a] = 1, start[b] = 0, lo[a] = 0, hi[a] = 1.5, lo[b] = -INFINITY, hi[b] = INFINITY;
    PeDiags d;
    pe_diag_clear(&d);
    PeFit *f = pe_fit_begin(&c.p, start, lo, hi, NULL, &d);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, pe_fit_step(f, 1000));
    TEST_ASSERT_TRUE(got(&c, f, "a", 0) == 1.5);
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 1.75, got(&c, f, "b", 0)); /* mean(y) - 1.5*mean(x) */
    pe_fit_free(f);

    start[a] = 2;
    TEST_ASSERT_NULL(pe_fit_begin(&c.p, start, lo, hi, NULL, &d));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "a"), d.items[0].msg);
    start[a] = 1, lo[a] = 2, hi[a] = 1;
    pe_diag_clear(&d);
    TEST_ASSERT_NULL(pe_fit_begin(&c.p, start, lo, hi, NULL, &d));
    start[a] = NAN;
    pe_diag_clear(&d);
    TEST_ASSERT_NULL(pe_fit_begin(&c.p, start, NULL, NULL, NULL, &d));
    TEST_ASSERT_EQUAL_STRING("Set a start value for a.", d.items[0].msg);
    case_close(&c);
}

static void test_fit_zero_start_and_scale(void) {
    char csv[2000] = "x,y\n";
    for (int i = 0; i < 20; i++) sprintf(csv + strlen(csv), "%d,%.17g\n", i, 3 * exp(-0.2 * i));
    Case c;
    PeFitStatus st;
    case_open(&c, "y = a*exp(-b*x)", csv);
    PeFit *f = case_fit(&c, &st, "a", 0.0, "b", 1.0, NULL);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, st);
    TEST_ASSERT_DOUBLE_WITHIN(3e-6, 3, got(&c, f, "a", 0));
    TEST_ASSERT_DOUBLE_WITHIN(2e-7, 0.2, got(&c, f, "b", 0));
    pe_fit_free(f);
    case_close(&c);

    strcpy(csv, "x,y\n");
    for (int i = 0; i < 20; i++) sprintf(csv + strlen(csv), "%.17g,%.17g\n", i * 1e9, 1e10 * exp(-1e-10 * (i * 1e9)));
    case_open(&c, "y = a*exp(-b*x)", csv);
    f = case_fit(&c, &st, "a", 3e9, "b", 3e-10, NULL);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, st);
    TEST_ASSERT_DOUBLE_WITHIN(1e4, 1e10, got(&c, f, "a", 0));
    TEST_ASSERT_DOUBLE_WITHIN(1e-16, 1e-10, got(&c, f, "b", 0));
    pe_fit_free(f);
    case_close(&c);
}

static void test_fit_domain_failure(void) {
    Case c;
    PeFitStatus st;
    case_open(&c, "y = log(a - x)", "x,y\n0,1\n1,0.8\n5,0.1\n");
    PeFit *f = case_fit(&c, &st, "a", 3.0, NULL);
    TEST_ASSERT_EQUAL_INT(PE_FIT_DOMAIN, st);
    TEST_ASSERT_EQUAL_INT(2, pe_fit_bad_obs(f));
    pe_fit_free(f);
    f = case_fit(&c, &st, "a", 30.0, NULL); /* recovers from trial points outside the domain */
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, st);
    TEST_ASSERT_GREATER_THAN_DOUBLE(5, got(&c, f, "a", 0));
    pe_fit_free(f);
    case_close(&c);
}

static void deficient(const char *model, const char *csv, double s1, double s2, double s3) {
    Case c;
    PeFitStatus st;
    case_open(&c, model, csv);
    PeFit *f = s3 == 0 ? case_fit(&c, &st, "a", s1, "b", s2, NULL) : case_fit(&c, &st, "a", s1, "b", s2, "k", s3, NULL);
    TEST_ASSERT_EQUAL_INT_MESSAGE(PE_FIT_RANK_DEFICIENT, st, model);
    pe_fit_free(f);
    case_close(&c);
}

static void test_fit_reports_unidentifiable_models(void) {
    deficient("y = a*b*x", "x,y\n1,2\n2,4.1\n3,5.9\n", 1, 1, 0);
    deficient("y = a*x + b", "x,y\n1,2\n", 1, 1, 0);
    deficient("y = a*exp(-k*x) + b", "x,y\n0,2\n1,2\n2,2\n3,2\n", 1, 1, 0.5);
}

static void test_fit_steps_do_not_change_the_result(void) {
    Nist n;
    nist_read("Misra1a", &n);
    Case c;
    case_open(&c, "y = b1*(1-exp(-b2*x))", n.csv);
    double start[2];
    start[case_index(&c, "b1", 0)] = 500;
    start[case_index(&c, "b2", 0)] = 0.0001;
    PeDiags d;
    pe_diag_clear(&d);
    PeFit *f = pe_fit_begin(&c.p, start, NULL, NULL, NULL, &d), *g = pe_fit_begin(&c.p, start, NULL, NULL, NULL, &d);
    pe_fit_step(f, 1000);
    int guard = 0;
    while (pe_fit_step(g, 1) == PE_FIT_RUNNING && guard < 1000) guard++;
    TEST_ASSERT_EQUAL_MEMORY(pe_fit_params(f), pe_fit_params(g), sizeof start);
    TEST_ASSERT_EQUAL_INT(pe_fit_iterations(f), pe_fit_iterations(g));
    pe_fit_free(f);
    pe_fit_free(g);

    f = pe_fit_begin(&c.p, start, NULL, NULL, NULL, &d);
    pe_fit_step(f, 1);
    pe_fit_cancel(f);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CANCELLED, pe_fit_step(f, 1000));
    pe_fit_free(f);
    case_close(&c);
}

static void test_fit_multi_start(void) {
    /* sin has many local minima in its frequency */
    char csv[3000] = "x,y\n";
    for (int i = 0; i < 40; i++) sprintf(csv + strlen(csv), "%.17g,%.17g\n", i * 0.1, 2 * sin(5 * i * 0.1));
    Case c;
    case_open(&c, "y = a*sin(w*x)", csv);
    const int a = case_index(&c, "a", 0), w = case_index(&c, "w", 0);
    double start[2], lo[2], hi[2];
    start[a] = 1, start[w] = 15, lo[a] = 0, hi[a] = 10, lo[w] = 0.1, hi[w] = 20;
    PeDiags d;
    pe_diag_clear(&d);
    const PeFitOptions many = {0, 20, 7};
    TEST_ASSERT_NULL(pe_fit_begin(&c.p, start, NULL, NULL, &many, &d));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "bounds"), d.items[0].msg);
    double first[2];
    for (int k = 0; k < 2; k++) {
        PeFit *f = pe_fit_begin(&c.p, start, lo, hi, &many, &d);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, pe_fit_step(f, 1000000));
        TEST_ASSERT_DOUBLE_WITHIN(1e-6, 5, pe_fit_params(f)[w]);
        if (k == 0) memcpy(first, pe_fit_params(f), sizeof first);
        else TEST_ASSERT_EQUAL_MEMORY(first, pe_fit_params(f), sizeof first);
        pe_fit_free(f);
    }
    case_close(&c);
}

static void test_fit_limits_free_parameters(void) {
    char csv[2000] = "run,x,y\n";
    for (int i = 0; i < 65; i++) sprintf(csv + strlen(csv), "%d,1,1\n%d,2,2\n", i, i);
    Case c;
    case_open(&c, "y = A*x\nper_run A", csv);
    double start[65];
    for (int i = 0; i < 65; i++) start[i] = 1;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_NULL(pe_fit_begin(&c.p, start, NULL, NULL, NULL, &d));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "64"), d.items[0].msg);
    case_close(&c);
}

/* Largest cosine between the residuals and a column of the Jacobian, worked out apart from the fit. */
static double steepness(const Case *c, const double *x) {
    const int n = pe_problem_nfree(&c->p), m = c->data.nobs;
    double yhat[200], jac[200 * 6], work[400], rr = 0, most = 0;
    int bad;
    TEST_ASSERT_TRUE(m <= 200 && n <= 6 && pe_predict_work(&c->p) <= 400);
    TEST_ASSERT_TRUE(pe_predict(&c->p, x, yhat, jac, work, &bad));
    for (int i = 0; i < m; i++) rr += pow(c->data.obs_y[i] - yhat[i], 2);
    for (int j = 0; j < n; j++) {
        double jj = 0, jr = 0;
        for (int i = 0; i < m; i++) jj += pow(jac[i * n + j], 2), jr += jac[i * n + j] * (c->data.obs_y[i] - yhat[i]);
        if (jj > 0 && rr > 0) most = fmax(most, fabs(jr) / sqrt(jj * rr));
    }
    return most;
}

static double noise(int i) { return 0.05 * sin(12.9898 * i + 1); }

/* Fit from every combination of starts. "Converged" must mean a flat point. */
static void sweep(const char *model, const char *csv, const char *const *names, const double starts[][5]) {
    Case c;
    case_open(&c, model, csv);
    const int n = pe_problem_nfree(&c.p);
    int total = 1, converged = 0;
    for (int j = 0; j < n; j++) total *= 5;
    for (int k = 0; k < total; k++) {
        double x[6];
        char msg[300];
        snprintf(msg, sizeof msg, "%s from", model);
        for (int j = 0, q = k; j < n; j++, q /= 5) {
            x[case_index(&c, names[j], 0)] = starts[j][q % 5];
            snprintf(msg + strlen(msg), sizeof msg - strlen(msg), " %s=%g", names[j], starts[j][q % 5]);
        }
        PeDiags d;
        pe_diag_clear(&d);
        PeFit *f = pe_fit_begin(&c.p, x, NULL, NULL, NULL, &d);
        if (pe_fit_step(f, 1000000) == PE_FIT_CONVERGED) {
            converged++;
            if (sqrt(pe_fit_sse(f)) > 1e-8) TEST_ASSERT_LESS_THAN_DOUBLE_MESSAGE(1e-5, steepness(&c, pe_fit_params(f)), msg);
        }
        pe_fit_free(f);
    }
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, converged, model);
    case_close(&c);
}

static void test_fit_converged_means_flat(void) {
    char csv[8000] = "x,y\n";
    for (int i = 0; i <= 40; i++) sprintf(csv + strlen(csv), "%d,%.17g\n", 50 * i, 8 / (1 + exp(1000 - 50.0 * i)) + noise(i));
    sweep("y = L/(1 + exp((m - x)/s))", csv, (const char *[]){"L", "m", "s"},
          (const double[][5]){{8, 1, 0, 20, 5}, {990, 1000, 500, 1500, 0}, {50, 5, 1, 200, 500}});
    strcpy(csv, "x,y\n");
    for (int i = 0; i <= 40; i++) sprintf(csv + strlen(csv), "%.17g,%.17g\n", 0.3 * i, 3 * exp(-pow((0.3 * i - 6) / 1.5, 2)) + noise(i));
    sweep("y = a*exp(-((x - m)/s)^2)", csv, (const char *[]){"a", "m", "s"},
          (const double[][5]){{1, 3, 0, -2, 10}, {5, 6, 0, 12, 3}, {0.1, 1, 5, 20, 0.5}});
    strcpy(csv, "x,y\n");
    for (int i = 0; i <= 20; i++) sprintf(csv + strlen(csv), "%d,%.17g\n", i, 2.0 * i + noise(i));
    sweep("y = b + a^2*x", csv, (const char *[]){"a", "b"}, (const double[][5]){{0, 1, 1e-3, -5, 100}, {1, 0, -10, 50, 1e4}});
    strcpy(csv, "x,y\n");
    for (int i = 0; i <= 40; i++) sprintf(csv + strlen(csv), "%.17g,%.17g\n", 0.25 * i, 1 + 2 * cos(1.3 * 0.25 * i) + noise(i));
    sweep("y = c + a*cos(w*x)", csv, (const char *[]){"c", "a", "w"},
          (const double[][5]){{0, 1, -3, 10, 2}, {1, 0, 5, -2, 0.1}, {0, 1, 2, 5, 0.3}});
}

static void test_fit_equivalent_forms_agree_or_fail(void) {
    char csv[8000] = "x,y\n";
    for (int i = 0; i <= 200; i++) sprintf(csv + strlen(csv), "%d,%.17g\n", 10 * i, 4 + 4 * tanh((10.0 * i - 1000.3) / 2));
    Case c;
    PeFitStatus st;
    case_open(&c, "y = L/(1 + exp((m - x)/s))", csv);
    PeFit *f = case_fit(&c, &st, "L", 8.0, "m", 990.0, "s", 50.0, NULL);
    if (st == PE_FIT_CONVERGED) TEST_ASSERT_DOUBLE_WITHIN(1e-3, 1, got(&c, f, "s", 0));
    pe_fit_free(f);
    case_close(&c);
}

/* A constant power of a product is flat in its other factors where one factor is zero. */
static void test_fit_constant_powers_at_zero(void) {
    const char *models[] = {"y = sqrt(D*x)", "y = 2*C*sqrt(D*x/3.14159)\nfixed C = 1", "y = (D*x)^0.5", "y = (x/D)^0.7", "y = exp(-sqrt(D*x))"};
    for (int k = 0; k < 5; k++) {
        char csv[2000] = "x,y\n";
        for (int i = 0; i < 9; i++) {
            const double x = i, D = 3;
            const double y[] = {sqrt(D * x), 2 * sqrt(D * x / 3.14159), sqrt(D * x), pow(x / D, 0.7), exp(-sqrt(D * x))};
            sprintf(csv + strlen(csv), "%d,%.17g\n", i, y[k]);
        }
        Case c;
        PeFitStatus st;
        case_open(&c, models[k], csv);
        PeFit *f = case_fit(&c, &st, "D", 1.0, NULL);
        TEST_ASSERT_EQUAL_INT_MESSAGE(PE_FIT_CONVERGED, st, models[k]);
        TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-6, 3, got(&c, f, "D", 0), models[k]);
        pe_fit_free(f);
        case_close(&c);
    }
}

void suite_fit(void) {
    RUN_TEST(test_fit_line);
    RUN_TEST(test_fit_decay);
    RUN_TEST(test_fit_per_run_parameters);
    RUN_TEST(test_fit_weights);
    RUN_TEST(test_fit_bounds);
    RUN_TEST(test_fit_zero_start_and_scale);
    RUN_TEST(test_fit_domain_failure);
    RUN_TEST(test_fit_reports_unidentifiable_models);
    RUN_TEST(test_fit_steps_do_not_change_the_result);
    RUN_TEST(test_fit_multi_start);
    RUN_TEST(test_fit_limits_free_parameters);
    RUN_TEST(test_fit_converged_means_flat);
    RUN_TEST(test_fit_equivalent_forms_agree_or_fail);
    RUN_TEST(test_fit_constant_powers_at_zero);
}
