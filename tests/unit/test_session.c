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
    RUN_TEST(test_session_fits_and_reports);
    RUN_TEST(test_report_rounds_to_the_standard_error);
    RUN_TEST(test_report_of_a_line);
    RUN_TEST(test_report_predictions_share_decimals);
    RUN_TEST(test_report_of_runs_and_weights);
    RUN_TEST(test_session_edit_during_fit);
    RUN_TEST(test_session_drops_old_results);
    RUN_TEST(test_session_rank_deficient);
    RUN_TEST(test_session_values_for_the_fitted_equation);
    RUN_TEST(test_session_unfinished_fit_has_no_intervals);
    RUN_TEST(test_session_crosscheck_blocks);
    RUN_TEST(test_session_template);
    RUN_TEST(test_session_flat_start_does_not_blame_the_data);
    RUN_TEST(test_session_overflow_inside_a_finite_model);
}
