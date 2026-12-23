#include "session.h"
#include "q_util.h"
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

    char *csv = pe_session_results_csv(s);
    char want[200];
    TEST_ASSERT_EQUAL_STRING_LEN("parameter,run,estimate,standard_error,lower,upper,status,level\na,,1.99,", csv, 71);
    snprintf(want, sizeof want, "%.10g,%.10g,%.10g,converged,0.9\n", v.stats->se[0], v.stats->lo[0], v.stats->hi[0]);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(csv, want), csv);
    free(csv);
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
        TEST_ASSERT_NULL(pe_session_results_csv(s));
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
    char *csv = pe_session_results_csv(s);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(csv, ",,,,not determined by the data,0.95\n"), csv);
    free(csv);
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
    RUN_TEST(test_session_edit_during_fit);
    RUN_TEST(test_session_drops_old_results);
    RUN_TEST(test_session_rank_deficient);
    RUN_TEST(test_session_unfinished_fit_has_no_intervals);
    RUN_TEST(test_session_crosscheck_blocks);
    RUN_TEST(test_session_template);
    RUN_TEST(test_session_flat_start_does_not_blame_the_data);
    RUN_TEST(test_session_overflow_inside_a_finite_model);
}
