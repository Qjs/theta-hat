#include "core/job.h"
#include "core/likelihood.h"
#include "session.h"
#include "q_util.h"
#include "report.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool import(PeSession *s, const char *name, const char *csv, bool append, PeDiags *d) {
    PeRawTable raw;
    const PeCsvOptions o = {0, false, false};
    const PeImportOptions io = {append, false};
    pe_diag_clear(d);
    if (!pe_csv_read(csv, strlen(csv), name, &o, &raw, d)) return false;
    const bool ok = pe_session_import(s, &raw, &name, 1, &io, d);
    pe_raw_free(&raw);
    return ok;
}
static void load(PeSession *s, const char *csv) {
    PeDiags d;
    TEST_ASSERT_TRUE_MESSAGE(import(s, "data.csv", csv, false, &d), d.n ? d.items[0].msg : csv);
}
static PeParamRow *row(PeSession *s, const char *name) {
    for (int i = 0; i < pe_session_nparam(s); i++)
        if (!strcmp(pe_session_param(s, i)->name, name)) return pe_session_param(s, i);
    return NULL;
}
static void start(PeSession *s, const char *name, f64 v) {
    PeParamRow *r = row(s, name);
    TEST_ASSERT_NOT_NULL_MESSAGE(r, name);
    r->start = v;
    pe_session_params_changed(s, false);
}
static PeView view(const PeSession *s) {
    PeView v;
    pe_session_view(s, &v);
    return v;
}
static void run(PeSession *s) {
    const char *why = "";
    TEST_ASSERT_TRUE_MESSAGE(pe_session_can_fit(s, &why), why);
    TEST_ASSERT_TRUE_MESSAGE(pe_session_fit(s, NULL), view(s).note);
    for (int i = 0; i < 1000 && view(s).fit_status == PE_FIT_RUNNING; i++) pe_session_tick(s, 5);
}
static const char *LINE = "x,y\n1,3.1\n2,4.9\n3,7.2\n4,8.8\n5,11.1\n";
static const char *CURVE = "x,y\n0,5\n1,3.1\n2,1.9\n3,1.5\n4,1.2\n5,1.1\n6,1.05\n";

static PeSession *line_session(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a*x + b");
    load(s, LINE);
    start(s, "a", 1);
    start(s, "b", 0);
    return s;
}
static PeSession *curve_session(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a*exp(-k*x) + b");
    load(s, CURVE);
    start(s, "a", 1);
    start(s, "b", 0);
    start(s, "k", 0.1);
    return s;
}

static void test_session_remembers_params_by_name(void) {
    PeSession *s = line_session();
    row(s, "b")->lo = -5;
    pe_session_params_changed(s, true);
    pe_session_set_text(s, "y = a*x");
    TEST_ASSERT_EQUAL_INT(1, pe_session_nparam(s));
    pe_session_set_text(s, "y = a*x +"); /* half typed: rows stay on screen */
    TEST_ASSERT_EQUAL_INT(1, pe_session_nparam(s));
    TEST_ASSERT_TRUE(view(s).errors->n > 0);
    TEST_ASSERT_NULL(view(s).model);
    pe_session_set_text(s, "y = b + a*x");
    TEST_ASSERT_TRUE(row(s, "b")->start == 0 && row(s, "b")->lo == -5 && row(s, "a")->start == 1);
    row(s, "b")->start = NAN; /* cleared by the user stays cleared */
    pe_session_params_changed(s, false);
    pe_session_set_text(s, "y = a*x");
    pe_session_set_text(s, "y = a*x + b");
    TEST_ASSERT_TRUE(isnan(row(s, "b")->start) && row(s, "b")->lo == -5);
    pe_session_free(s);
}

static void test_session_blocks_until_ready(void) {
    PeSession *s = pe_session_new();
    const char *why = NULL;
    TEST_ASSERT_FALSE(pe_session_can_fit(s, &why));
    TEST_ASSERT_EQUAL_STRING("Write a model first.", why);
    pe_session_set_text(s, "y = a*exp(-k*x)");
    TEST_ASSERT_FALSE(pe_session_can_fit(s, &why));
    TEST_ASSERT_EQUAL_STRING("Load some data first.", why);
    TEST_ASSERT_EQUAL_INT(0, view(s).data_errors->total);
    load(s, CURVE);
    start(s, "a", 1);
    TEST_ASSERT_FALSE(pe_session_can_fit(s, &why));
    TEST_ASSERT_EQUAL_STRING("Set a start value for k.", why);
    TEST_ASSERT_FALSE(pe_session_fit(s, NULL));
    start(s, "k", 1);
    TEST_ASSERT_TRUE(pe_session_can_fit(s, &why));
    pe_session_set_text(s, "y = a*exp(-kk*x)"); /* misspelled */
    TEST_ASSERT_TRUE(isnan(row(s, "kk")->start));
    TEST_ASSERT_FALSE(pe_session_can_fit(s, &why));
    TEST_ASSERT_EQUAL_STRING("Set a start value for kk.", why);
    pe_session_set_text(s, "y = a*exp(-k*x");
    TEST_ASSERT_FALSE(pe_session_can_fit(s, &why));
    TEST_ASSERT_EQUAL_STRING("Correct the model first.", why);
    pe_session_set_text(s, "y = a*exp(-k*x)");
    pe_session_edit_cell(s, 1, 1, "oops");
    TEST_ASSERT_FALSE(pe_session_can_fit(s, &why));
    TEST_ASSERT_EQUAL_STRING("Correct the data first.", why);
    TEST_ASSERT_EQUAL_INT(2, view(s).data_errors->items[0].line);
    pe_session_free(s);
}

/* A plain sample needs no start value: the mean of the column is the obvious one. */
static void test_session_starts_a_plain_sample(void) {
    static const char *const models[] = {"y = m\nobjective normal", "y = m", "y = m\nobjective gamma"};
    for (int i = 0; i < ARRAY_LEN(models); i++) {
        PeSession *s = pe_session_new();
        load(s, "x,y\n1,2\n2,5\n3,\n4,11\n");
        pe_session_set_text(s, models[i]);
        const char *why = NULL;
        TEST_ASSERT_TRUE_MESSAGE(pe_session_can_fit(s, &why), why);
        run(s);
        const PeView v = view(s);
        TEST_ASSERT_EQUAL_INT_MESSAGE(PE_FIT_CONVERGED, v.fit_status, v.note);
        TEST_ASSERT_DOUBLE_WITHIN(1e-6, 6, v.params[0]);
        TEST_ASSERT_TRUE(isnan(row(s, "m")->start)); /* not kept: y = m may be the beginning of y = m*x */
        TEST_ASSERT_EQUAL_DOUBLE(6, pe_session_start(s, 0));
        pe_session_set_text(s, "y = m*x");
        TEST_ASSERT_TRUE(isnan(pe_session_start(s, 0)));
        TEST_ASSERT_FALSE(pe_session_can_fit(s, &why));
        pe_session_free(s);
    }
}

static void test_session_fits_and_reports(void) {
    PeSession *s = line_session();
    run(s);
    PeView v = view(s);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, v.fit_status);
    TEST_ASSERT_TRUE(v.started && v.stats->intervals_ok);
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 1.99, v.params[0]);
    TEST_ASSERT_EQUAL_STRING_LEN("Converged after ", v.note, 16);
    pe_session_tick(s, 1);
    TEST_ASSERT_EQUAL_UINT(v.version, view(s).version); /* nothing changed */
    const f64 wide = v.stats->hi[0] - v.stats->lo[0], a = v.params[0];
    pe_session_set_level(s, 0.90);
    TEST_ASSERT_NOT_EQUAL(v.version, view(s).version);
    v = view(s);
    TEST_ASSERT_TRUE(v.stats->hi[0] - v.stats->lo[0] < wide && v.params[0] == a);

    pe_session_free(s);
}

static void report_has(const PeSession *s, int points, const char *piece) {
    char *text = pe_report(s, true, points);
    TEST_ASSERT_NOT_NULL_MESSAGE(text, piece);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, piece), text);
    free(text);
}
static void report_lacks(const PeSession *s, const char *piece) {
    char *text = pe_report(s, true, 10);
    TEST_ASSERT_NOT_NULL_MESSAGE(text, piece);
    TEST_ASSERT_NULL_MESSAGE(strstr(text, piece), text);
    free(text);
}

static void test_report_rounds_to_the_standard_error(void) {
    const struct {
        f64 value, se;
        const char *want;
    } cases[] = {
        {4.012281758, 0.0708353, "4.012 ± 0.071"},
        {0.4702172, 0.0221067, "0.470 ± 0.022"},
        {1.9999, 0.0996, "2.00 ± 0.10"}, /* the error rounds up to one more digit */
        {-0.0001, 0.5, "0.00 ± 0.50"},
        {123456.7, 1234, "123457 ± 1234"},
        {3.1e10, 4.2e8, "3.100e+10 ± 0.042e+10"},
        {-1.5e-9, 2e-11, "-1.500e-09 ± 0.020e-09"},
        {2, 0, "2 ± 0"},
        {1.99, 1e-15, "1.99 ± 1e-15"},
    };
    for (int i = 0; i < ARRAY_LEN(cases); i++) {
        char text[80];
        pe_format_estimate(cases[i].value, cases[i].se, text, sizeof text);
        TEST_ASSERT_EQUAL_STRING(cases[i].want, text);
    }
}

/* Reference: closed formulas for a straight line. x has mean 3 and Sxx 10; a = 1.99, b = 1.05,
 * SSE = 0.107, s = 0.188856, t(0.975, 3) = 3.182446. */
static void test_report_of_a_line(void) {
    PeSession *s = line_session();
    run(s);
    char *text = pe_report(s, true, 10);
    TEST_ASSERT_NOT_NULL(text);
    TEST_ASSERT_EQUAL_STRING_LEN("y = a*x + b\n\nConverged after ", text, 29);
    free(text);
    report_has(s, 10, "5 measurements, 3 degrees of freedom.\n");
    report_has(s, 10, "\nParameters: estimate ± standard error (95% CI)\n"
                      "  a = 1.990 ± 0.060  (1.800, 2.180)\n"
                      "  b = 1.05 ± 0.20    (0.42, 1.68)\n");
    PeView v = view(s);
    PeReportRow row;
    pe_report_row(&v, 0, &row);
    TEST_ASSERT_EQUAL_STRING("a", row.label);
    TEST_ASSERT_EQUAL_STRING("1.990 ± 0.060", row.estimate);
    TEST_ASSERT_EQUAL_STRING("(1.800, 2.180)", row.interval);
    report_has(s, 10, "\nPredictions at the measurements\n"
                      "  x  y measured  y predicted  95% CI          95% PI\n"
                      "  1  3.1         3.04         (2.57, 3.51)    (2.28, 3.80)\n");
    report_has(s, 10, "\nResidual standard deviation: 0.1889\n");
    report_lacks(s, "more");
    report_has(s, 2, "\n  3 more measurements are not listed.\n");
    pe_session_set_level(s, 0.90);
    report_has(s, 10, "90% PI");
    text = pe_report(s, false, 0);
    TEST_ASSERT_EQUAL_STRING_LEN("Parameters: ", text, 12);
    TEST_ASSERT_NULL_MESSAGE(strstr(text, "Predictions"), text);
    free(text);
    pe_session_free(s);
}

/* The band is narrowest in the middle, where it alone would ask for one more decimal. */
static void test_report_predictions_share_decimals(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a*x + b");
    load(s, "x,y\n1,1.07\n2,1.91\n3,3.06\n4,3.89\n5,5.09\n6,6.02\n7,6.93\n");
    start(s, "a", 1);
    start(s, "b", 0);
    run(s);
    char *text = pe_report(s, false, 10);
    TEST_ASSERT_NOT_NULL(text);
    int rows = 0;
    for (const char *p = strstr(text, "95% PI\n") + 7; *p == ' '; p = strchr(p, '\n') + 1, rows++) {
        char x[20], y[20], fit[20], lo[20];
        TEST_ASSERT_EQUAL_INT(4, sscanf(p, "%19s %19s %19s %19s", x, y, fit, lo));
        TEST_ASSERT_EQUAL_INT_MESSAGE(3, strlen(strchr(fit, '.') + 1), text);
        TEST_ASSERT_EQUAL_INT_MESSAGE(4, strlen(strchr(lo, '.') + 1), text); /* and a comma */
    }
    TEST_ASSERT_EQUAL_INT(7, rows);
    free(text);
    pe_session_free(s);
}

static void test_report_of_runs_and_weights(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a*x + b\nper_run b\nobjective least_squares weights w");
    load(s, "run,x,y,w\nfirst,1,3.1,1\nfirst,2,4.9,1\nfirst,3,7.2,2\n\"two\nlines\",1,5.2,1\n\"two\nlines\",2,6.9,1\n\"two\nlines\",3,9.1,1\n");
    start(s, "a", 1);
    start(s, "b", 0);
    run(s);
    report_has(s, 10, "\n  b [first] ");
    report_has(s, 10, "\n  run        x  y measured  y predicted  95% CI");
    report_has(s, 10, "\n  first      1  3.1 ");
    report_lacks(s, "two\nlines");
    report_lacks(s, " PI");
    report_has(s, 10, "No prediction intervals: the weight of a new measurement is not known.\n");
    report_has(s, 10, "\nResidual standard deviation for weight 1: ");
    pe_session_free(s);
}

static void test_session_edit_during_fit(void) {
    for (int kind = 0; kind < 6; kind++) {
        PeSession *s = curve_session();
        TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
        pe_session_tick(s, 0);
        TEST_ASSERT_EQUAL_INT(PE_FIT_RUNNING, view(s).fit_status);
        TEST_ASSERT_NULL(view(s).params);
        PeDiags d;
        if (kind == 0) pe_session_set_text(s, "y = a*exp(-k*x)");
        if (kind == 1) pe_session_edit_cell(s, 0, 1, "6");
        if (kind == 2) TEST_ASSERT_TRUE(import(s, "more.csv", CURVE, true, &d));
        if (kind == 3) pe_session_cancel(s);
        if (kind == 4) pe_session_add_column(s, "note");
        if (kind == 5) row(s, "a")->hi = 100, pe_session_params_changed(s, true);
        TEST_ASSERT_TRUE(view(s).started);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CANCELLED, view(s).fit_status);
        pe_session_tick(s, 5);
        TEST_ASSERT_EQUAL_INT(PE_FIT_CANCELLED, view(s).fit_status);
        TEST_ASSERT_NULL(view(s).params);
        TEST_ASSERT_NULL(view(s).stats);
        TEST_ASSERT_NULL(pe_report(s, true, 10));
        pe_session_free(s);
    }
}

static void test_session_drops_old_results(void) {
    PeSession *s = line_session();
    PeDiags d;
    run(s);
    TEST_ASSERT_FALSE(import(s, "other.csv", "p,q\n1,2\n", true, &d)); /* refused: everything stays */
    TEST_ASSERT_NOT_NULL(view(s).params);
    TEST_ASSERT_NOT_NULL(view(s).stats);
    pe_session_set_text(s, "y = a*x + b"); /* same text: nothing changed */
    TEST_ASSERT_NOT_NULL(view(s).params);
    pe_session_edit_cell(s, 0, 1, "3.1"); /* same value */
    TEST_ASSERT_NOT_NULL(view(s).params);

    const u32 before = view(s).version;
    pe_session_set_text(s, "y = log(a - x)");
    TEST_ASSERT_NOT_EQUAL(before, view(s).version);
    TEST_ASSERT_NULL(view(s).params);
    TEST_ASSERT_FALSE(view(s).started);
    start(s, "a", 2.5);
    run(s);
    PeView v = view(s);
    TEST_ASSERT_EQUAL_INT(PE_FIT_DOMAIN, v.fit_status);
    TEST_ASSERT_NULL(v.params);
    TEST_ASSERT_NULL(v.stats);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(v.note, "y"), v.note);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(v.note, "data.csv line 4"), v.note);
    pe_session_clear_table(s);
    TEST_ASSERT_EQUAL_INT(0, view(s).table->nrow);
    pe_session_free(s);
}

static void test_session_rank_deficient(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a*b*x");
    load(s, LINE);
    start(s, "a", 1);
    start(s, "b", 1);
    run(s);
    const PeView v = view(s);
    TEST_ASSERT_EQUAL_INT(PE_FIT_RANK_DEFICIENT, v.fit_status);
    TEST_ASSERT_NOT_NULL(v.params);
    TEST_ASSERT_FALSE(v.stats->intervals_ok);
    TEST_ASSERT_EQUAL_INT(1, v.warnings->total);
    report_has(s, 10, "The fit stopped after ");
    report_has(s, 10, "\nNo standard errors or intervals: ");
    report_has(s, 10, "\nWarning: ");
    report_has(s, 10, "\nValues reached, not to be relied on without the message above\n  a = ");
    report_lacks(s, "±");
    report_lacks(s, " CI");
    report_lacks(s, "Predictions");
    pe_session_free(s);
}

static void boot(PeSession *s, PeBootMethod method, int refits) {
    const PeBootOptions o = {method, refits, 1};
    TEST_ASSERT_TRUE_MESSAGE(pe_session_bootstrap(s, &o), view(s).boot_note);
    for (int i = 0; i < 100000 && view(s).boot_running; i++) pe_session_tick(s, 5);
    TEST_ASSERT_NOT_NULL(view(s).boot);
}

static void test_session_bootstrap(void) {
    PeSession *s = line_session();
    const PeBootOptions o = {PE_BOOT_RESIDUAL, 2000, 1};
    TEST_ASSERT_FALSE(pe_session_bootstrap(s, &o)); /* no fit yet */
    TEST_ASSERT_EQUAL_STRING("Fit the model first.", view(s).boot_note);
    run(s);
    const u32 before = view(s).version;
    boot(s, PE_BOOT_RESIDUAL, 2000);
    PeView v = view(s);
    TEST_ASSERT_NOT_EQUAL(before, v.version);
    TEST_ASSERT_EQUAL_INT(2000, v.boot->done);
    TEST_ASSERT_NOT_NULL(v.params);
    const f64 lo = v.boot->lo[0];
    pe_session_set_level(s, 0.8);
    TEST_ASSERT_TRUE(view(s).boot->lo[0] > lo);
    pe_session_set_level(s, 0.95);

    PeReportBoot b;
    v = view(s);
    pe_report_boot_row(&v, 0, &b);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(b.estimate, " ± 0.0"), b.estimate);
    TEST_ASSERT_TRUE(b.interval[0] == '(' && (b.change[0] == '+' || b.change[0] == '-' || b.change[0] == '0'));
    char text[600];
    pe_report_boot_verdict(&v, text, sizeof text);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, "standard error"), text);
    report_has(s, 10, "\nBootstrap: 2000 refits, drawing residuals, seed 1\n");
    report_has(s, 10, b.interval);

    pe_session_set_text(s, "y = a*x + b + 0"); /* any change to the model removes it */
    TEST_ASSERT_NULL(view(s).boot);
    run(s);
    TEST_ASSERT_NULL(view(s).boot);
    report_lacks(s, "Bootstrap");
    pe_session_free(s);
}

static void test_session_bootstrap_cancel_and_restart(void) {
    PeSession *s = curve_session();
    run(s);
    const f64 a = view(s).params[0];
    const PeBootOptions o = {PE_BOOT_ROW, 20000, 1};
    TEST_ASSERT_TRUE(pe_session_bootstrap(s, &o));
    TEST_ASSERT_TRUE(view(s).boot_running && view(s).boot_refits == 20000);
    pe_session_cancel(s);
    PeView v = view(s);
    TEST_ASSERT_FALSE(v.boot_running);
    TEST_ASSERT_NULL(v.boot);
    TEST_ASSERT_EQUAL_STRING("Cancelled.", v.boot_note);
    TEST_ASSERT_TRUE(v.fit_status == PE_FIT_CONVERGED && v.params[0] == a && v.stats); /* the fit stays */
    TEST_ASSERT_TRUE(pe_session_bootstrap(s, &o));
    TEST_ASSERT_TRUE(pe_session_fit(s, NULL)); /* a new fit replaces both */
    v = view(s);
    TEST_ASSERT_FALSE(v.boot_running);
    TEST_ASSERT_NULL(v.params);
    pe_session_free(s);
}

/* Helpers with a memory of their own, as web workers are. */
static void test_session_bootstrap_shared(void) {
    PeSession *s = curve_session(), *alone = curve_session();
    run(s);
    run(alone);
    boot(alone, PE_BOOT_ROW, 300);
    const PeBootOptions o = {PE_BOOT_ROW, 300, 1};
    size_t len;
    TEST_ASSERT_NULL(pe_session_boot_share(s, &len)); /* none is running */
    TEST_ASSERT_TRUE(pe_session_bootstrap(s, &o));
    u8 *bytes = pe_session_boot_share(s, &len);
    TEST_ASSERT_NOT_NULL(bytes);
    PeJob *job = pe_job_read(bytes, len);
    TEST_ASSERT_NOT_NULL(job);
    for (int i = 0; i < 10; i++) pe_session_tick(s, 5);
    TEST_ASSERT_EQUAL_INT(0, view(s).boot_done); /* left to them */
    const int id = view(s).boot_id, stride = pe_job_stride(job);
    f64 *out = malloc((size_t)(40 * stride) * sizeof *out);
    int from, n;
    TEST_ASSERT_EQUAL_INT(0, pe_session_boot_claim(s, id - 1, 40, &from));
    for (int k = 0; k < 3; k++) {
        TEST_ASSERT_EQUAL_INT(40, n = pe_session_boot_claim(s, id, 40, &from));
        if (k == 1) continue; /* this one never answers */
        pe_job_run(job, from, n, out);
        const int before = view(s).boot_done;
        TEST_ASSERT_TRUE(pe_session_boot_put(s, id - 1, from, n, out, (size_t)(n * stride))); /* late, not wrong */
        TEST_ASSERT_EQUAL_INT(before, view(s).boot_done);
        TEST_ASSERT_FALSE(pe_session_boot_put(s, id, from, n, out, 1));
        TEST_ASSERT_TRUE(pe_session_boot_put(s, id, from, n, out, (size_t)(n * stride)));
    }
    TEST_ASSERT_EQUAL_INT(80, view(s).boot_done);
    pe_session_boot_alone(s);
    for (int i = 0; i < 100000 && view(s).boot_running; i++) pe_session_tick(s, 5);
    const PeBootResult *a = view(alone).boot, *b = view(s).boot;
    TEST_ASSERT_NOT_NULL(b);
    TEST_ASSERT_EQUAL_MEMORY(a->se, b->se, (size_t)a->nfree * sizeof *a->se);
    TEST_ASSERT_EQUAL_MEMORY(a->lo, b->lo, (size_t)a->nfree * sizeof *a->lo);

    TEST_ASSERT_TRUE(pe_session_bootstrap(s, &o)); /* a second one, wholly by helpers */
    TEST_ASSERT_NOT_EQUAL(id, view(s).boot_id);
    free(bytes);
    bytes = pe_session_boot_share(s, &len);
    while ((n = pe_session_boot_claim(s, view(s).boot_id, 40, &from)) > 0) {
        pe_job_run(job, from, n, out);
        TEST_ASSERT_TRUE(pe_session_boot_put(s, view(s).boot_id, from, n, out, (size_t)(n * stride)));
    }
    b = view(s).boot; /* there at once, without a tick */
    TEST_ASSERT_NOT_NULL(b);
    TEST_ASSERT_EQUAL_MEMORY(a->hi, b->hi, (size_t)a->nfree * sizeof *a->hi);

    TEST_ASSERT_TRUE(pe_session_bootstrap(s, &o)); /* cancelled: a late answer changes nothing */
    free(bytes);
    bytes = pe_session_boot_share(s, &len);
    const int late = view(s).boot_id;
    n = pe_session_boot_claim(s, late, 40, &from);
    pe_job_run(job, from, n, out);
    pe_session_cancel(s);
    TEST_ASSERT_TRUE(pe_session_boot_put(s, late, from, n, out, (size_t)(n * stride)));
    TEST_ASSERT_FALSE(view(s).boot_running);
    TEST_ASSERT_EQUAL_STRING("Cancelled.", view(s).boot_note);
    pe_session_boot_alone(s);
    TEST_ASSERT_TRUE(pe_session_bootstrap(s, &o)); /* the next one is not theirs until it is shared */
    pe_session_tick(s, 5);
    TEST_ASSERT_TRUE(!view(s).boot_running || view(s).boot_done > 0);
    free(out);
    free(bytes);
    pe_job_free(job);
    pe_session_free(s);
    pe_session_free(alone);
}

/* Made-up refits, to see what is said about them. */
static void test_session_bootstrap_verdict(void) {
    PeSession *s = line_session();
    run(s);
    boot(s, PE_BOOT_RESIDUAL, 500);
    PeView v = view(s);
    PeBootResult r = *v.boot;
    const PeDiags none = {0};
    f64 se[2], bias[2] = {0, 0}, lo[2], hi[2];
    for (int i = 0; i < 2; i++) se[i] = v.stats->se[i], lo[i] = v.stats->lo[i], hi[i] = v.stats->hi[i];
    r.se = se, r.bias = bias, r.lo = lo, r.hi = hi;
    v.boot = &r;
    v.boot_warnings = &none;
    char text[600];
    pe_report_boot_verdict(&v, text, sizeof text);
    TEST_ASSERT_EQUAL_STRING_LEN("The bootstrap agrees with the intervals of the fit", text, 50);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, "need no correction"), text);
    hi[1] += se[1];
    bias[1] = se[1] / 2;
    pe_report_boot_verdict(&v, text, sizeof text);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, "moves the interval of b by 1.0 standard errors"), text);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, "Use the bootstrap intervals."), text);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, "b too high, by about 50% of its standard error"), text);
    PeReportBoot b;
    pe_report_boot_row(&v, 1, &b);
    TEST_ASSERT_EQUAL_STRING("+16%", b.change); /* one more on 2 x 3.18 standard errors */
    r.se[0] = NAN;
    pe_report_boot_row(&v, 0, &b);
    TEST_ASSERT_EQUAL_STRING("-", b.estimate);
    pe_session_free(s);
}

static const char *SAMPLE = "y\n1.2\n0.7\n2.9\n4.1\n1.9\n3.3\n0.9\n2.2\n5.6\n1.4\n";

static PeSession *sample_session(const char *csv, const char *model) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, model);
    load(s, csv);
    start(s, "m", 1);
    run(s);
    return s;
}

static void fit_as(PeSession *s, const char *model) {
    pe_session_set_text(s, model);
    run(s);
}

static void test_session_compares_fits(void) {
    PeSession *s = sample_session(SAMPLE, "# a sample\ny = m\nobjective gamma");
    PeView v = view(s);
    TEST_ASSERT_EQUAL_INT(1, v.compared->n);
    TEST_ASSERT_EQUAL_INT(v.compared->fit[0].id, v.compared_id);
    TEST_ASSERT_EQUAL_STRING("y = m", v.compared->fit[0].equation);
    char text[500];
    pe_report_compare_verdict(&v, text, sizeof text);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, "fit again"), text);
    fit_as(s, "y = m\nobjective normal");
    fit_as(s, "y = m\nobjective lognormal");
    v = view(s);
    TEST_ASSERT_EQUAL_INT(3, v.compared->n);
    /* AICc from the reference log-likelihoods of test_likelihood.c */
    const f64 want[] = {4 + 2 * 16.6152282223 + 12.0 / 7, 4 + 2 * 16.6970281698 + 12.0 / 7, 4 + 2 * 18.1443832357 + 12.0 / 7};
    const PeObjective order[] = {PE_LOGNORMAL, PE_GAMMA, PE_NORMAL};
    const f64 total = 1 + exp((want[0] - want[1]) / 2) + exp((want[0] - want[2]) / 2);
    for (int i = 0; i < 3; i++) {
        const PeCompared *f = &v.compared->fit[i];
        TEST_ASSERT_EQUAL_INT(order[i], f->objective);
        TEST_ASSERT_EQUAL_INT(2, f->nlik);
        TEST_ASSERT_DOUBLE_WITHIN(1e-7, want[i], f->aicc);
        TEST_ASSERT_DOUBLE_WITHIN(1e-7, want[i] - want[0], f->behind);
        TEST_ASSERT_DOUBLE_WITHIN(1e-7, exp((want[0] - want[i]) / 2) / total, f->share);
    }
    TEST_ASSERT_EQUAL_INT(2, v.compared_id); /* the third */
    pe_report_compare_verdict(&v, text, sizeof text);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, "cannot tell C (lognormal) and A (gamma) apart"), text);
    report_has(s, 0, "lognormal");
    report_has(s, 0, "cannot tell C (lognormal) and A (gamma) apart");
    /* the curve over the histogram is the density itself, as every prediction is the same */
    TEST_ASSERT_DOUBLE_WITHIN(1e-12, pe_lik_density(PE_LOGNORMAL, 2, v.params[0], v.stats->scatter), pe_compare_density(v.compared, 0, 0, 2));

    TEST_ASSERT_TRUE(pe_compare_is_sample(v.compared, 0, 0));
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 5, pe_compare_expected(v.compared, 0, 0, 0, v.params[0])); /* half lie below the median */
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 10, pe_compare_expected(v.compared, 0, 0, 0, 1e9));

    fit_as(s, "# only a comment differs\ny  =  m\nobjective gamma"); /* the same model again */
    v = view(s);
    TEST_ASSERT_EQUAL_INT(3, v.compared->n);
    TEST_ASSERT_EQUAL_INT(0, v.compared_id);
    pe_session_compare_remove(s, 1);
    v = view(s);
    TEST_ASSERT_EQUAL_INT(2, v.compared->n);
    TEST_ASSERT_EQUAL_INT(-1, v.compared_id);
    TEST_ASSERT_DOUBLE_WITHIN(1e-7, want[2] - want[0], v.compared->fit[1].behind);
    pe_session_edit_cell(s, 0, 0, "1.3"); /* other data: none of it holds */
    TEST_ASSERT_EQUAL_INT(0, view(s).compared->n);
    run(s);
    TEST_ASSERT_EQUAL_INT(1, view(s).compared->n);
    load(s, SAMPLE);
    TEST_ASSERT_EQUAL_INT(0, view(s).compared->n);
    run(s);
    TEST_ASSERT_TRUE(pe_session_load_example(s, 0));
    TEST_ASSERT_EQUAL_INT(0, view(s).compared->n);
    pe_session_free(s);
}

static void test_session_compares_only_what_can_be_compared(void) {
    PeSession *s = sample_session("y,z\n1,2\n2,3\n3,5\n5,9\n4,6\n7,8\n", "y = m");
    TEST_ASSERT_EQUAL_INT(1, view(s).compared->n);
    fit_as(s, "y = m*z");
    TEST_ASSERT_FALSE(pe_compare_is_sample(view(s).compared, view(s).compared->fit[0].nlik == 2 && view(s).compared->fit[0].equation[5] == '*' ? 0 : 1, 0));
    pe_session_compare_remove(s, -1);
    fit_as(s, "y = m");
    fit_as(s, "z = m"); /* another column */
    PeView v = view(s);
    TEST_ASSERT_EQUAL_INT(1, v.compared->n);
    TEST_ASSERT_EQUAL_INT(-1, v.compared_id);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(v.compared_note, "other measurements"), v.compared_note);
    pe_session_compare_remove(s, -1);
    TEST_ASSERT_EQUAL_INT(0, view(s).compared->n);
    run(s);
    TEST_ASSERT_EQUAL_INT(1, view(s).compared->n);
    pe_session_free(s);

    s = sample_session("y\n1\n2\n3\n", "y = m"); /* n = 3 leaves nothing for the correction */
    v = view(s);
    TEST_ASSERT_TRUE(v.stats->intervals_ok);
    TEST_ASSERT_EQUAL_INT(0, v.compared->n);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(v.compared_note, "at least 4 measurements"), v.compared_note);
    pe_session_free(s);

    s = sample_session("x,y\n1,2\n2,4\n3,6\n4,8\n5,10\n", "y = m*x"); /* no scatter at all */
    v = view(s);
    TEST_ASSERT_EQUAL_INT(0, v.compared->n);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(v.compared_note, "passes through every measurement"), v.compared_note);
    pe_session_free(s);

    s = sample_session(SAMPLE, "y = m"); /* a full table says so rather than drop one */
    for (int i = 1; i <= PE_MOST_COMPARED; i++) {
        char model[40];
        snprintf(model, sizeof model, "y = m + %d", i);
        fit_as(s, model);
    }
    v = view(s);
    TEST_ASSERT_EQUAL_INT(PE_MOST_COMPARED, v.compared->n);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(v.compared_note, "Remove one"), v.compared_note);
    pe_session_free(s);
}

static void test_session_no_likelihood_without_intervals(void) {
    PeSession *s = sample_session(SAMPLE, "y = m");
    PeView v = view(s);
    char text[100];
    TEST_ASSERT_TRUE(pe_report_likelihood(&v, text, sizeof text));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(text, ", AICc "), text);
    pe_session_param(s, 0)->hi = 2; /* below the best value, so the estimate ends on the bound */
    pe_session_params_changed(s, true);
    run(s);
    v = view(s);
    TEST_ASSERT_TRUE(v.fit_status == PE_FIT_CONVERGED && v.params[0] == 2 && !v.stats->intervals_ok);
    TEST_ASSERT_FALSE(pe_report_likelihood(&v, text, sizeof text));
    TEST_ASSERT_EQUAL_STRING("", text);
    report_lacks(s, "AICc");
    pe_session_free(s);
}

static void test_session_likelihood_report(void) {
    PeSession *s = sample_session(SAMPLE, "y = m\nobjective gamma");
    PeView v = view(s);
    PeReportRow r;
    TEST_ASSERT_TRUE(pe_report_scatter_row(&v, &r));
    TEST_ASSERT_EQUAL_STRING("Shape of y", r.label);
    TEST_ASSERT_EQUAL_STRING_LEN("2.7 ± 1.1", r.estimate, 10);
    report_has(s, 0, "Shape of y");
    report_has(s, 0, "Log-likelihood -16.697, AICc 39.108");
    fit_as(s, "y = m\nobjective lognormal");
    v = view(s);
    TEST_ASSERT_TRUE(pe_report_scatter_row(&v, &r));
    TEST_ASSERT_EQUAL_STRING("SD of log(y)", r.label);
    fit_as(s, "y = m");
    v = view(s);
    TEST_ASSERT_FALSE(pe_report_scatter_row(&v, &r));
    pe_session_free(s);

    s = pe_session_new(); /* a prediction below 0 */
    pe_session_set_text(s, "y = a - x\nobjective gamma");
    load(s, "x,y\n1,4\n2,3\n3,2\n4,1\n");
    start(s, "a", 2);
    TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
    pe_session_tick(s, 100);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(view(s).note, "above 0"), view(s).note);
    pe_session_free(s);
}

static void value_is(const PeView *v, const char *name, const char *want) {
    char text[PE_NAME_CAP] = "unset";
    for (int i = 0; i < v->model->prog->nname; i++)
        if (!strcmp(v->model->prog->names[i], name)) pe_report_value(v, i, text, sizeof text);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want, text, name);
}

static void test_session_values_for_the_fitted_equation(void) {
    PeSession *s = line_session();
    pe_session_set_text(s, "y = a*x + b*g\nfixed g = 2.5");
    start(s, "a", 1);
    start(s, "b", 1);
    TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
    pe_session_tick(s, 1000);
    PeView v = view(s);
    TEST_ASSERT_TRUE(v.stats && v.stats->intervals_ok);
    value_is(&v, "a", "1.990");
    value_is(&v, "g", "2.5");
    value_is(&v, "x", "");
    value_is(&v, "y", "");
    /* two parameters that cannot be told apart: no number may look like a result */
    pe_session_set_text(s, "y = a*c*x + b*g\nfixed g = 2.5");
    start(s, "c", 1);
    TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
    pe_session_tick(s, 1000);
    v = view(s);
    TEST_ASSERT_NOT_NULL(v.params);
    value_is(&v, "a", "");
    value_is(&v, "g", "");
    pe_session_free(s);
}

static void test_session_unfinished_fit_has_no_intervals(void) {
    PeSession *s = curve_session();
    const PeFitOptions two = {2, 1, 0};
    TEST_ASSERT_TRUE(pe_session_fit(s, &two));
    pe_session_tick(s, 50);
    const PeView v = view(s);
    TEST_ASSERT_EQUAL_INT(PE_FIT_MAX_ITER, v.fit_status);
    TEST_ASSERT_NOT_NULL(v.params);
    TEST_ASSERT_NULL(v.stats);
    PeReportRow row;
    pe_report_row(&v, 0, &row);
    TEST_ASSERT_NULL(strstr(row.estimate, "±"));
    TEST_ASSERT_EQUAL_STRING("", row.interval);
    report_has(s, 10, "Stopped after 2 steps without settling.");
    report_lacks(s, "±");
    report_lacks(s, " CI");
    pe_session_free(s);
}

static void test_session_crosscheck_blocks(void) {
    PeSession *s = line_session();
    start(s, "b", 1);
    pe_session_break_tape(s);
    TEST_ASSERT_FALSE(pe_session_fit(s, NULL));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(view(s).note, "y"), view(s).note);
    TEST_ASSERT_FALSE(view(s).started);
    TEST_ASSERT_NULL(view(s).params);
    pe_session_free(s);
}

static void test_session_unsettled_fit_names_the_weak_data(void) {
    char csv[1000] = "t,T,y\n";
    for (int i = 0; i < 12; i++)
        sprintf(csv + strlen(csv), "%d,%g,%.6f\n", i, 60 + i % 2 * 0.1, 8 - i / (2 * pow(10, -(i % 2) * 0.01)) + 0.03 * sin(i * 12.9898 + 1));
    PeSession *s = pe_session_new();
    load(s, csv);
    pe_session_set_text(s, "y = b - t/D\nD = R*10^((60 - T)/z)");
    start(s, "b", 7), start(s, "R", 3), start(s, "z", 8);
    pe_session_params_changed(s, false);
    TEST_ASSERT_TRUE(pe_session_fit(s, &(PeFitOptions){.max_iter = 3}));
    while (view(s).fit_status == PE_FIT_RUNNING) pe_session_tick(s, 100);
    const PeView v = view(s);
    TEST_ASSERT_EQUAL_INT(PE_FIT_MAX_ITER, v.fit_status);
    TEST_ASSERT_NULL(v.stats);
    report_has(s, 10, "T only runs from 60 to 60.1");
    pe_session_free(s);
}

/* A start where nothing changes the predictions says nothing about the data. */
static void test_session_flat_start_does_not_blame_the_data(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a*(1 - exp(-k*x))");
    load(s, "x,y\n1,0.98\n2,1.66\n4,2.39\n8,2.88\n12,2.97\n");
    start(s, "a", 0);
    start(s, "k", 0);
    run(s);
    const PeView v = view(s);
    TEST_ASSERT_EQUAL_INT(PE_FIT_RANK_DEFICIENT, v.fit_status);
    TEST_ASSERT_NULL_MESSAGE(strstr(v.note, "the data cannot determine"), v.note);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(v.warnings->items[0].msg, "Try other start values"), v.warnings->items[0].msg);
    start(s, "a", 1);
    start(s, "k", 1);
    run(s);
    TEST_ASSERT_EQUAL_INT(PE_FIT_CONVERGED, view(s).fit_status);
    pe_session_free(s);
}

static void test_session_overflow_inside_a_finite_model(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a/(1 + g)\ng = exp(x)");
    load(s, "x,y\n0,1.5\n1,0.8\n2,0.36\n800,0\n");
    start(s, "a", 1);
    run(s);
    TEST_ASSERT_EQUAL_INT_MESSAGE(PE_FIT_CONVERGED, view(s).fit_status, view(s).note);
    TEST_ASSERT_DOUBLE_WITHIN(0.1, 3, view(s).params[0]);

    pe_session_set_text(s, "y = a/(1 + (2/x)^2)");
    TEST_ASSERT_FALSE(pe_session_fit(s, NULL));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(view(s).note, "division"), view(s).note);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(view(s).note, "data.csv line 2"), view(s).note);
    TEST_ASSERT_NULL_MESSAGE(strstr(view(s).note, "Internal"), view(s).note);
    pe_session_free(s);
}

static void template_is(const PeSession *s, const char *header) {
    char *csv = pe_session_template_csv(s);
    TEST_ASSERT_EQUAL_STRING_LEN(header, csv, strlen(header));
    TEST_ASSERT_EQUAL_CHAR('\n', csv[strlen(header)]);
    PeRawTable raw;
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE_MESSAGE(pe_csv_read(csv, strlen(csv), "t.csv", &(PeCsvOptions){0, false, false}, &raw, &d), csv);
    TEST_ASSERT_EQUAL_INT(2, raw.nrow);
    for (int i = 0; i < raw.ncol * raw.nrow; i++)
        TEST_ASSERT_TRUE(raw.cells[i].kind == PE_CELL_NUM || !strcmp(raw.names[i % raw.ncol], "run"));
    pe_raw_free(&raw);
    free(csv);
}

static void test_session_template(void) {
    PeSession *s = pe_session_new();
    template_is(s, "x,y");
    pe_session_set_text(s, "y = a*x + b*z");
    start(s, "a", 1);
    start(s, "b", 1);
    template_is(s, "x,z,y");
    load(s, "x,z,y,extra\n1,2,3,4\n2,3,4,5\n3,3,3,3\n");
    template_is(s, "x,z,y");
    pe_session_set_text(s, "y = a*g + b*z\ng = x^2\nper_run b\nobjective least_squares weights w2");
    pe_session_clear_table(s);
    template_is(s, "run,z,x,w2,y");
    pe_session_free(s);
}

void suite_session(void) {
    RUN_TEST(test_session_remembers_params_by_name);
    RUN_TEST(test_session_blocks_until_ready);
    RUN_TEST(test_session_starts_a_plain_sample);
    RUN_TEST(test_session_fits_and_reports);
    RUN_TEST(test_report_rounds_to_the_standard_error);
    RUN_TEST(test_report_of_a_line);
    RUN_TEST(test_report_predictions_share_decimals);
    RUN_TEST(test_report_of_runs_and_weights);
    RUN_TEST(test_session_edit_during_fit);
    RUN_TEST(test_session_drops_old_results);
    RUN_TEST(test_session_rank_deficient);
    RUN_TEST(test_session_bootstrap);
    RUN_TEST(test_session_bootstrap_cancel_and_restart);
    RUN_TEST(test_session_bootstrap_shared);
    RUN_TEST(test_session_bootstrap_verdict);
    RUN_TEST(test_session_compares_fits);
    RUN_TEST(test_session_compares_only_what_can_be_compared);
    RUN_TEST(test_session_likelihood_report);
    RUN_TEST(test_session_no_likelihood_without_intervals);
    RUN_TEST(test_session_values_for_the_fitted_equation);
    RUN_TEST(test_session_unfinished_fit_has_no_intervals);
    RUN_TEST(test_session_crosscheck_blocks);
    RUN_TEST(test_session_template);
    RUN_TEST(test_session_unsettled_fit_names_the_weak_data);
    RUN_TEST(test_session_flat_start_does_not_blame_the_data);
    RUN_TEST(test_session_overflow_inside_a_finite_model);
}
