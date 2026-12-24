#include "core/likelihood.h"
#include "engine/engine.h"
#include "core/helptext.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *LINE = "x,y\n1,3.1\n2,4.9\n3,7.2\n4,8.8\n5,11.1\n";

static void add_file(PeEngine *e, const char *csv) { pe_engine_file(e, "data.csv", csv, strlen(csv)); }
static PeEngine *setup(const char *model, const char *csv) {
    PeEngine *e = pe_engine_new();
    pe_engine_model(e, model);
    if (csv) {
        add_file(e, csv);
        pe_engine_load(e, 0, false, false);
    }
    return e;
}
static void start(PeEngine *e, const char *name, f64 v) { TEST_ASSERT_TRUE_MESSAGE(pe_engine_param(e, name, v, NAN, NAN), name); }
static PeEngine *line(void) {
    PeEngine *e = setup("y = a*x + b", LINE);
    start(e, "a", 1);
    start(e, "b", 0);
    return e;
}
static bool fit(PeEngine *e) { return pe_engine_fit(e, 0.95, 1, 1); }
static void has(const char *json, const char *text) {
    char msg[1200];
    snprintf(msg, sizeof msg, "%s not in %.1000s", text, json);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(json, text), msg);
}
static void lacks(const char *json, const char *text) { TEST_ASSERT_NULL_MESSAGE(strstr(json, text), json); }
/* The number after the nth "key": that follows section; NaN for null. */
static f64 number(const char *json, const char *section, const char *key, int nth) {
    char find[80];
    snprintf(find, sizeof find, "\"%s\":", key);
    const char *s = strstr(json, section);
    TEST_ASSERT_NOT_NULL_MESSAGE(s, section);
    for (int i = 0; i <= nth; i++) {
        s = strstr(s, find);
        TEST_ASSERT_NOT_NULL_MESSAGE(s, find);
        s += strlen(find);
    }
    return *s == 'n' ? NAN : strtod(s, NULL);
}
/* The first entry of a list of messages contains text. */
static void first(const char *json, const char *list, const char *text) {
    char find[40], msg[400] = "";
    snprintf(find, sizeof find, "\"%s\":[{\"message\":\"", list);
    const char *s = strstr(json, find);
    TEST_ASSERT_NOT_NULL_MESSAGE(s, json);
    s += strlen(find);
    snprintf(msg, sizeof msg, "%.*s", (int)strcspn(s, "}"), s);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(msg, text), msg);
}

/* ---- checking ---- */

static void test_engine_check_lists_roles(void) {
    PeEngine *e = setup("y = a*exp(-k*x) + c\nk = k0*z\nfixed c = 2\nper_run a", "run,x,z,y,note\nA,0,1,5,hi\nA,1,1,,\nB,2,3,4,\n");
    pe_engine_param(e, "a", 5, 0, NAN);
    const char *j = pe_engine_check_json(e);
    has(j, "\"ok\":true,\"errors\":[]");
    has(j, "\"inputs\":[\"x\",\"z\"]");
    has(j, "\"outputs\":[\"y\"],\"sub_equations\":[\"k\"],\"fixed\":[{\"name\":\"c\",\"value\":2}]");
    has(j, "{\"name\":\"a\",\"per_run\":true,\"start\":5,\"lower\":0,\"upper\":null}");
    has(j, "{\"name\":\"k0\",\"per_run\":false,\"start\":null,\"lower\":null,\"upper\":null}");
    has(j, "\"ready\":false,\"why_not\":\"Set a start value for k0.\"");
    has(j, "\"rows\":3,\"runs\":[\"A\",\"B\"],\"skipped_measurements\":1");
    has(j, "{\"name\":\"y\",\"role\":\"output\",\"numbers\":2,\"blanks\":1,\"other\":0,\"minimum\":4,\"maximum\":5}");
    has(j, "{\"name\":\"note\",\"role\":\"unused\",\"numbers\":0,\"blanks\":2,\"other\":1,\"minimum\":null,\"maximum\":null}");
    has(j, "{\"name\":\"run\",\"role\":\"run\"");
    start(e, "k0", 1);
    has(pe_engine_check_json(e), "\"ready\":true,\"why_not\":null");
    pe_engine_free(e);

    e = setup("y = a*x\nobjective least_squares weights w", "x,y,w\n1,2,1\n2,4,1\n");
    has(pe_engine_check_json(e), "{\"name\":\"w\",\"role\":\"weight\"");
    pe_engine_free(e);
}

static void test_engine_check_without_data(void) {
    PeEngine *e = setup("y = a*x", NULL);
    const char *j = pe_engine_check_json(e);
    has(j, "\"ok\":true");
    has(j, "\"data\":null");
    first(j, "warnings", "columns");
    pe_engine_free(e);
}

static void test_engine_errors_are_located(void) {
    PeEngine *e = setup("y = a*x + b\nb = 2 +* c", LINE);
    const char *j = pe_engine_check_json(e);
    has(j, "\"ok\":false");
    has(j, "\"source\":\"model\",\"line\":2,\"column\":");
    lacks(j, "\"message\":\"Correct the model first."); /* it says nothing new */
    TEST_ASSERT_FALSE(fit(e));
    j = pe_engine_fit_json(e);
    has(j, "\"status\":\"failed\"");
    has(j, "\"line\":2");
    pe_engine_free(e);

    e = setup("y = a*x", "x,y\n1,2\n2,oops\n");
    j = pe_engine_check_json(e);
    first(j, "errors", "data.csv line 3, column y");
    has(j, "\"source\":\"data\",\"row\":2,\"column\":2,\"help\":\"numbers\"");
    pe_engine_free(e);

    e = setup("y = a*x", "x,y\n1,2,3\n"); /* refused before it becomes a table */
    j = pe_engine_check_json(e);
    has(j, "\"ok\":false");
    first(j, "errors", "data.csv");
    has(j, "\"data\":null");
    pe_engine_free(e);
}

static void test_engine_unknown_parameter(void) {
    PeEngine *e = setup("y = Vmax*x/(Km + x)", LINE);
    start(e, "Km", 1);
    start(e, "Vmax", 1);
    TEST_ASSERT_FALSE(pe_engine_param(e, "Vmx", 1, NAN, NAN));
    const char *j = pe_engine_check_json(e);
    first(j, "errors", "Vmx");
    first(j, "errors", "Vmax");
    first(j, "errors", "Km");
    TEST_ASSERT_FALSE(fit(e));
    j = pe_engine_fit_json(e);
    has(j, "\"status\":\"failed\"");
    lacks(j, "\"value\":");
    pe_engine_free(e);
}

static void test_engine_notes_become_warnings(void) {
    PeEngine *e = setup("y = a*x", "x;y\n1,5;3\n2,5;5\n");
    const char *j = pe_engine_check_json(e);
    has(j, "\"help\":\"decimal-commas\"");
    first(j, "warnings", "values like 1,5");
    pe_engine_free(e);

    e = pe_engine_new();
    pe_engine_model(e, "y = a*x");
    add_file(e, "x;y\n1,5;3\n2,5;5\n");
    TEST_ASSERT_TRUE(pe_engine_load(e, 0, true, false));
    j = pe_engine_check_json(e);
    has(j, "\"ok\":true");
    has(j, "\"minimum\":1.5,\"maximum\":2.5");
    pe_engine_free(e);

    e = setup("y = a*x", "1,2\n2,4\n3,6\n");
    first(pe_engine_check_json(e), "warnings", "looks like data");
    pe_engine_free(e);
    e = setup("y = a*x", "x,y\n1,2\n,\n3,6\n");
    first(pe_engine_check_json(e), "warnings", "1 empty row");
    pe_engine_free(e);
}

/* ---- fitting ---- */

static void test_engine_equals_the_app(void) {
    PeSession *s = pe_session_new();
    for (int i = 0; i < pe_example_count(); i++) {
        TEST_ASSERT_TRUE(pe_session_load_example(s, i));
        char *csv = NULL;
        size_t n = 0, cap = 0;
        PeView v;
        pe_session_view(s, &v);
        for (int r = -1; r < v.table->nrow; r++) /* the table as a file again */
            for (int c = 0; c < v.table->ncol; c++) {
                const char *cell = r < 0 ? v.table->names[c] : pe_table_text(v.table, r, c);
                if (n + strlen(cell) + 3 > cap) TEST_ASSERT_NOT_NULL(csv = realloc(csv, cap = (cap + strlen(cell) + 100) * 2));
                n += (size_t)sprintf(csv + n, "%s%c", cell, c + 1 < v.table->ncol ? ',' : '\n');
            }
        PeEngine *e = setup(pe_session_text(s), csv);
        free(csv);
        for (int k = 0; k < pe_session_nparam(s); k++) {
            const PeParamRow *r = pe_session_param(s, k);
            TEST_ASSERT_TRUE(pe_engine_param(e, r->name, r->start, r->lo, r->hi));
        }
        TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
        while (pe_session_view(s, &v), v.fit_status == PE_FIT_RUNNING) pe_session_tick(s, 100);
        TEST_ASSERT_TRUE(fit(e));
        const char *j = pe_engine_fit_json(e);
        has(j, "\"status\":\"converged\"");
        has(j, "\"summary\":\"Converged");
        for (int k = 0; k < v.stats->nfree; k++) {
            TEST_ASSERT_TRUE(number(j, "\"estimates\":", "value", k) == v.params[k]);
            TEST_ASSERT_TRUE(number(j, "\"estimates\":", "standard_error", k) == v.stats->se[k]);
            TEST_ASSERT_TRUE(number(j, "\"estimates\":", "lower", k) == v.stats->lo[k]);
            TEST_ASSERT_TRUE(number(j, "\"estimates\":", "upper", k) == v.stats->hi[k]);
        }
        TEST_ASSERT_TRUE(number(j, "{", "log_likelihood", 0) == v.stats->loglik);
        TEST_ASSERT_TRUE(number(j, "{", "aicc", 0) == v.stats->aicc);
        const bool relative = pe_objective_relative(v.model->objective);
        TEST_ASSERT_TRUE(relative == !strstr(j, "\"sum_of_squares\"") && relative == !strstr(j, "\"residual_sd\""));
        if (relative) TEST_ASSERT_TRUE(number(j, "\"scatter\":", "value", 0) == v.stats->scatter);
        else TEST_ASSERT_TRUE(number(j, "{", "sum_of_squares", 0) == v.sse);
        TEST_ASSERT_TRUE(number(j, "{", "degrees_of_freedom", 0) == v.stats->df);
        if (!relative) TEST_ASSERT_TRUE(number(j, "{", "residual_sd", 0) == sqrt(v.stats->s2));
        TEST_ASSERT_EQUAL_INT(v.iterations, (int)number(j, "{", "iterations", 0));
        const char *corr = strstr(j, "\"correlation\":[[");
        TEST_ASSERT_NOT_NULL(corr);
        TEST_ASSERT_TRUE(strtod(corr + 16, NULL) == 1);
        has(j, "\"level\":0.94999999999999996,\"starts\":1,\"seed\":1");
        has(j, "\"engine_version\":\"0.1.0\"");
        has(j, "\"model\":\"");
        pe_engine_free(e);
    }
    pe_session_free(s);
}

static void test_engine_unsound_fits_have_no_intervals(void) {
    PeEngine *e = setup("y = a*b*x", LINE);
    start(e, "a", 1);
    start(e, "b", 1);
    TEST_ASSERT_TRUE(fit(e));
    const char *j = pe_engine_fit_json(e);
    has(j, "\"status\":\"not_determined\"");
    has(j, "\"summary\":\"Not determined");
    first(j, "warnings", "a and b");
    lacks(j, "standard_error");
    lacks(j, "correlation\":[");
    pe_engine_free(e);

    e = setup("y = a*(1 - exp(-k*x))", "x,y\n1,1\n2,1.8\n3,2.5\n4,3.1\n5,3.6\n");
    start(e, "a", 1);
    start(e, "k", 100); /* so large that the curve is flat */
    TEST_ASSERT_TRUE(fit(e));
    j = pe_engine_fit_json(e);
    has(j, "\"summary\":\"Not determined");
    first(j, "warnings", "k has no effect");
    lacks(j, "standard_error");
    pe_engine_free(e);

    e = setup("y = a*(1 - exp(-k*x))", "x,y\n1,1\n2,2\n3,3\n4,4\n5,5\n"); /* a grows without end */
    start(e, "a", 1);
    start(e, "k", 1);
    TEST_ASSERT_TRUE(fit(e));
    j = pe_engine_fit_json(e);
    has(j, "\"status\":\"not_converged\"");
    has(j, "\"summary\":\"Not converged");
    first(j, "warnings", "without settling");
    lacks(j, "standard_error");
    lacks(j, "correlation\":[");
    pe_engine_free(e);

    e = setup("y = a*x + b", LINE);
    pe_engine_param(e, "a", 1, 0, 1.5);
    start(e, "b", 0);
    TEST_ASSERT_TRUE(fit(e));
    j = pe_engine_fit_json(e);
    has(j, "\"summary\":\"Converged, but without intervals");
    first(j, "warnings", "a is at its upper bound");
    lacks(j, "standard_error");
    lacks(j, "\"upper\":1.5,\"value\"");
    pe_engine_free(e);
}

static void test_engine_summary_admits_weak_data(void) {
    char csv[600] = "s,v\n";
    for (int i = 0; i < 10; i++) /* only far above K, where the curve is flat */
        sprintf(csv + strlen(csv), "%d,%.6f\n", 200 + 20 * i, 10 * (200 + 20 * i) / (205. + 20 * i) + 0.03 * sin(i * 12.9898 + 1));
    PeEngine *e = setup("v = V*s/(K + s)", csv);
    start(e, "V", 5);
    start(e, "K", 2);
    TEST_ASSERT_TRUE(fit(e));
    const char *j = pe_engine_fit_json(e);
    has(j, "\"status\":\"converged\"");
    has(j, "steps. Warning: This data determines K only weakly");
    has(j, "standard_error");
    pe_engine_free(e);

    /* A warning about something else must not hide why there are no intervals. */
    strcpy(csv, "t,p,q\n");
    for (int i = 0; i < 10; i++) sprintf(csv + strlen(csv), "%d,%.6f,%.6f\n", i, 2. * i + 0.03 * sin(i * 12.9898), 500. * i + 90 * sin(i * 7.7));
    e = setup("p = a*t + b\nq = c*t", csv);
    start(e, "a", 1), start(e, "c", 1);
    TEST_ASSERT_TRUE(pe_engine_param(e, "b", 1, 1, 5));
    TEST_ASSERT_TRUE(fit(e));
    j = pe_engine_fit_json(e);
    has(j, "p hardly counts");
    first(j, "warnings", "b is at its lower bound");
    pe_engine_free(e);
}

static void test_engine_weights_by_column(void) {
    char csv[600] = "t,p,q\n";
    for (int i = 0; i < 10; i++) sprintf(csv + strlen(csv), "%d,%.6f,%.6f\n", i, 2. * i + 1 + 0.03 * sin(i * 12.9898), 500. * i + 90 * sin(i * 7.7));
    PeEngine *e = setup("p = a*t + b\nq = c*a*t\nobjective least_squares weights by_column", csv);
    start(e, "a", 1), start(e, "b", 1), start(e, "c", 1);
    TEST_ASSERT_TRUE(fit(e));
    const char *j = pe_engine_fit_json(e);
    has(j, "\"residual_sds\":[{\"name\":\"p\",\"value\":0.0");
    lacks(j, "\"sum_of_squares\""); /* of weighted residuals, it is always the number of measurements */
    lacks(j, "hardly counts");
    pe_engine_free(e);
}

static void test_engine_fit_options(void) {
    PeEngine *e = line();
    TEST_ASSERT_FALSE(pe_engine_fit(e, 95, 1, 1));
    first(pe_engine_fit_json(e), "errors", "level");
    pe_engine_free(e);
    e = line();
    TEST_ASSERT_FALSE(pe_engine_fit(e, 0.95, 101, 1));
    pe_engine_free(e);
    e = line();
    TEST_ASSERT_FALSE(pe_engine_fit(e, 0.95, 1, 1.5));
    pe_engine_free(e);
    e = line();
    TEST_ASSERT_FALSE(pe_engine_fit(e, 0.95, 5, 1)); /* several starts need bounds */
    first(pe_engine_fit_json(e), "errors", "bounds");
    pe_engine_free(e);
    e = setup("y = a*x + b", LINE);
    start(e, "a", 1);
    TEST_ASSERT_FALSE(fit(e));
    first(pe_engine_fit_json(e), "errors", "Set a start value for b.");
    pe_engine_free(e);
}

/* ---- predicting ---- */

static void test_engine_predicts_the_textbook_line(void) {
    PeEngine *e = line();
    const f64 at[] = {1, 2, 3, 4, 5, 7.5}, y[] = {3.1, 4.9, 7.2, 8.8, 11.1};
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_TRUE(pe_engine_point(e, NULL));
        TEST_ASSERT_TRUE(pe_engine_point_value(e, "x", at[i]));
    }
    TEST_ASSERT_TRUE(fit(e));
    const char *j = pe_engine_predict_json(e);
    f64 ym = 0, sxy = 0, sse = 0;
    for (int i = 0; i < 5; i++) ym += y[i] / 5;
    for (int i = 0; i < 5; i++) sxy += (at[i] - 3) * y[i];
    const f64 a = sxy / 10, b = ym - 3 * a, t = 3.182446305284263; /* 97.5% point, 3 degrees of freedom */
    for (int i = 0; i < 5; i++) sse += (y[i] - a * at[i] - b) * (y[i] - a * at[i] - b);
    for (int i = 0; i < 6; i++) {
        const f64 value = a * at[i] + b, lever = 0.2 + (at[i] - 3) * (at[i] - 3) / 10, s = sqrt(sse / 3);
        const char *p = "\"predictions\":";
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, value, number(j, p, "value", i));
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, value - t * s * sqrt(lever), number(j, p, "confidence_lower", i));
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, value + t * s * sqrt(lever), number(j, p, "confidence_upper", i));
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, value - t * s * sqrt(1 + lever), number(j, p, "prediction_lower", i));
        TEST_ASSERT_DOUBLE_WITHIN(1e-9, value + t * s * sqrt(1 + lever), number(j, p, "prediction_upper", i));
    }
    pe_engine_free(e);
}

static const char *RUNS = "run,x,y,w\nA,0,5,1\nA,1,3,2\nA,2,2,1\nB,0,8,1\nB,1,5,2\nB,2,3,1\n";
static PeEngine *runs(void) {
    PeEngine *e = setup("y = a*g\ng = exp(-k*x)\nper_run a\nobjective least_squares weights w", RUNS);
    start(e, "a", 5);
    start(e, "k", 0.5);
    return e;
}

static void test_engine_predicts_each_run(void) {
    PeEngine *e = runs();
    for (int r = 0; r < 6; r++) {
        TEST_ASSERT_TRUE(pe_engine_point(e, r < 3 ? "A" : "B"));
        TEST_ASSERT_TRUE(pe_engine_point_value(e, "x", r % 3));
    }
    TEST_ASSERT_TRUE(fit(e));
    const char *j = pe_engine_predict_json(e);
    PeView v;
    pe_session_view(pe_engine_session(e), &v);
    const PeProblem p = {v.model, v.tape, v.data};
    f64 yhat[6], *work = malloc(pe_predict_work(&p) * sizeof *work);
    TEST_ASSERT_TRUE(pe_predict(&p, v.params, yhat, NULL, work, NULL));
    free(work);
    const char *s = strstr(j, "\"predictions\":");
    for (int i = 0; i < 6; i++) {
        s = strstr(s + 1, "{\"equation\":\"y\"");
        TEST_ASSERT_NOT_NULL(s);
        TEST_ASSERT_DOUBLE_WITHIN(1e-12 * yhat[i], yhat[i], number(s, "{", "value", 0));
    }
    s = strstr(j, "{\"equation\":\"g\"");
    TEST_ASSERT_NOT_NULL(s);
    char one[400];
    snprintf(one, sizeof one, "%.*s", (int)strcspn(s, "}"), s);
    has(one, "confidence_lower");
    lacks(j, "prediction_lower"); /* weighted, and the weight of a new measurement is unknown */
    has(j, "\"inputs\":{\"x\":2},\"run\":\"B\"");
    has(j, "because its weight is not known");
    pe_engine_free(e);
}

static void refuse_point(const char *run, const char *input, const char *fragment) {
    PeEngine *e = runs();
    if (pe_engine_point(e, run) && input) pe_engine_point_value(e, input, 1);
    fit(e);
    const char *j = pe_engine_predict_json(e);
    has(j, "\"ok\":false");
    first(j, "errors", fragment);
    has(j, "\"predictions\":[]");
    pe_engine_free(e);
}

static void test_engine_refuses_bad_points(void) {
    refuse_point("A", NULL, "needs a value for x");
    refuse_point("A", "z", "z is not an input");
    refuse_point("C", "x", "no run named C");
    refuse_point(NULL, "x", "needs a run");
    PeEngine *e = line();
    pe_engine_point(e, NULL);
    TEST_ASSERT_FALSE(pe_engine_point_value(e, "x", NAN));
    first(pe_engine_predict_json(e), "errors", "finite");
    pe_engine_free(e);
}

static void test_engine_unsound_predictions_have_no_limits(void) {
    PeEngine *e = setup("y = a*b*x", LINE);
    start(e, "a", 1);
    start(e, "b", 1);
    pe_engine_point(e, NULL);
    pe_engine_point_value(e, "x", 2);
    TEST_ASSERT_TRUE(fit(e));
    const char *j = pe_engine_predict_json(e);
    TEST_ASSERT_TRUE(isfinite(number(j, "\"predictions\":", "value", 0)));
    has(j, "\"summary\":\"Not determined");
    lacks(j, "confidence_lower");
    lacks(j, "prediction_lower");
    pe_engine_free(e);

    e = setup("y = a + b*log(x)", LINE); /* no value there */
    start(e, "a", 1);
    start(e, "b", 1);
    pe_engine_point(e, NULL);
    pe_engine_point_value(e, "x", -1);
    TEST_ASSERT_TRUE(fit(e));
    j = pe_engine_predict_json(e);
    TEST_ASSERT_TRUE(isnan(number(j, "\"predictions\":", "value", 0)));
    first(j, "warnings", "y has no finite value at point 1");
    pe_engine_free(e);
}

/* ---- the bootstrap ---- */

static void test_engine_bootstrap(void) {
    PeEngine *e = line();
    pe_engine_point(e, NULL);
    pe_engine_point_value(e, "x", 3);
    TEST_ASSERT_TRUE(fit(e));
    const char *j = pe_engine_predict_json(e);
    lacks(j, "\"bootstrap\"");
    has(j, "\"intervals_from\":\"fit\"");
    const f64 before = number(j, "\"predictions\":", "confidence_lower", 0);
    TEST_ASSERT_TRUE(pe_engine_bootstrap(e, "auto", 1000, 5));
    j = pe_engine_predict_json(e);
    has(j, "\"ok\":true");
    has(j, "\"bootstrap\":{\"draw\":\"residuals\",\"refits\":1000,\"failed\":0,\"seed\":5,\"summary\":\"The bootstrap ");
    has(j, "\"intervals_from\":\"bootstrap\"");
    PeView v;
    pe_session_view(pe_engine_session(e), &v);
    TEST_ASSERT_TRUE(number(j, "\"bootstrap\":", "bias", 0) == v.boot->bias[0]);
    TEST_ASSERT_TRUE(number(j, "\"bootstrap\":", "standard_error", 1) == v.boot->se[1]);
    TEST_ASSERT_TRUE(number(j, "\"bootstrap\":", "lower", 0) == v.boot->lo[0] && number(j, "\"bootstrap\":", "upper", 1) == v.boot->hi[1]);
    f64 ci[2], pi[2], x = 3, *work = malloc(pe_boot_limits_work(v.boot_fits) * sizeof *work);
    TEST_ASSERT_TRUE(pe_boot_limits(v.boot_fits, 0, 0, &x, 0.95, ci, pi, work));
    free(work);
    TEST_ASSERT_TRUE(ci[0] != before && number(j, "\"predictions\":", "confidence_lower", 0) == ci[0]);
    TEST_ASSERT_TRUE(number(j, "\"predictions\":", "prediction_upper", 0) == pi[1]);
    j = pe_engine_fit_json(e);
    has(j, "\"bootstrap\":{");
    has(j, "Bootstrap: 1000 refits, drawing residuals, seed 5");
    has(j, "Predictions at the measurements, with the limits of the fit");
    pe_engine_free(e);
}

static void test_engine_bootstrap_ways(void) {
    PeEngine *e = setup("y = a*x\nobjective gamma", LINE);
    start(e, "a", 1);
    TEST_ASSERT_TRUE(fit(e));
    TEST_ASSERT_TRUE(pe_engine_bootstrap(e, "auto", 200, 1));
    has(pe_engine_fit_json(e), "\"draw\":\"fitted\"");
    TEST_ASSERT_TRUE(pe_engine_bootstrap(e, "rows", 200, 1));
    has(pe_engine_fit_json(e), "\"draw\":\"rows\"");
    TEST_ASSERT_FALSE(pe_engine_bootstrap(e, "runs", 200, 1)); /* a warning: the fit is still good */
    const char *j = pe_engine_fit_json(e);
    has(j, "\"ok\":true");
    first(j, "warnings", "There is no bootstrap: To draw whole runs, the data need a run column");
    lacks(j, "\"bootstrap\":{");
    pe_engine_free(e);

    e = setup("y = a*x + b\nper_run b", "run,x,y\nA,0,1.1\nA,1,2.9\nA,2,5.2\nB,0,3\nB,1,5.1\nB,2,6.8\nC,0,0.1\nC,1,1.8\nC,2,4.1\n");
    start(e, "a", 1);
    start(e, "b", 1);
    pe_engine_point(e, "B");
    pe_engine_point_value(e, "x", 1);
    TEST_ASSERT_TRUE(fit(e));
    TEST_ASSERT_TRUE(pe_engine_bootstrap(e, "runs", 200, 1));
    j = pe_engine_predict_json(e);
    has(j, "3 runs these intervals are rough");
    has(j, "The bootstrap gives no limits for y at point 1");
    lacks(j, "confidence_lower");
    has(j, "{\"name\":\"b\",\"run\":\"A\",\"bias\":null,\"standard_error\":null,\"lower\":null,\"upper\":null}");
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &(PeEngineChart){"fit", NULL, NULL, 1, true, false, 400, 300}));
    j = pe_engine_chart_json(e);
    has(j, "so y has no bootstrap bands.");
    lacks(j, "pointwise bands"); /* there are none to explain */
    pe_engine_free(e);
}

static void test_engine_bootstrap_refuses(void) {
    const struct { const char *draw; int refits; f64 seed; const char *why; } bad[] = {
        {"cards", 200, 1, "auto, residuals, fitted, rows or runs"}, {"rows", 99, 1, "from 100 to 20000"}, {"rows", 200, 0.5, "whole number"}};
    for (int i = 0; i < ARRAY_LEN(bad); i++) {
        PeEngine *e = line();
        TEST_ASSERT_TRUE(fit(e));
        TEST_ASSERT_FALSE(pe_engine_bootstrap(e, bad[i].draw, bad[i].refits, bad[i].seed));
        const char *j = pe_engine_fit_json(e);
        has(j, "\"ok\":false");
        first(j, "errors", bad[i].why);
        pe_engine_free(e);
    }
    PeEngine *e = setup("y = a*b*x", LINE); /* not determined: no bootstrap, and no limits by another road */
    start(e, "a", 1);
    start(e, "b", 1);
    TEST_ASSERT_TRUE(fit(e));
    TEST_ASSERT_FALSE(pe_engine_bootstrap(e, "rows", 200, 1));
    const char *j = pe_engine_fit_json(e);
    has(j, "\"summary\":\"Not determined");
    has(j, "There is no bootstrap");
    lacks(j, "\"bootstrap\":{");
    lacks(j, "standard_error");
    pe_engine_free(e);
    e = setup("y = a*", LINE); /* an earlier error is the one to report */
    TEST_ASSERT_FALSE(fit(e));
    TEST_ASSERT_FALSE(pe_engine_bootstrap(e, "rows", 200, 1));
    lacks(pe_engine_fit_json(e), "There is no bootstrap");
    pe_engine_free(e);
}

/* ---- charts ---- */

static PeEngineChart chart(const char *kind) { return (PeEngineChart){kind, NULL, NULL, 1, true, false, 400, 300}; }

static void test_engine_draws_a_chart(void) {
    PeEngine *e = line();
    TEST_ASSERT_TRUE(fit(e));
    PeEngineChart c = chart("fit");
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &c));
    const char *j = pe_engine_chart_json(e);
    has(j, "\"ok\":true");
    has(j, "\"estimates\":[{\"name\":\"a\"");
    has(j, "\"chart\":{\"kind\":\"fit\",\"equation\":\"y\",\"x_axis\":\"x\",\"width\":400,\"height\":300");
    has(j, "\"description\":\"y against x, 1 curve. 95% pointwise bands.");
    c.bands = false;
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &c));
    lacks(pe_engine_chart_json(e), "bands.");
    TEST_ASSERT_TRUE(pe_engine_bootstrap(e, "auto", 300, 1));
    c.bands = true;
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &c));
    has(pe_engine_chart_json(e), "95% pointwise bands from 300 bootstrap refits. Darker: the curve itself.");
    c = chart("residuals");
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &c));
    has(pe_engine_chart_json(e), "\"x_axis\":\"predicted\"");
    pe_engine_free(e);

    e = runs();
    TEST_ASSERT_TRUE(fit(e));
    c = chart("equation");
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &c));
    has(pe_engine_chart_json(e), "\"equation\":\"g\"");
    c = chart("fit");
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &c));
    has(pe_engine_chart_json(e), "y against x, 2 curves: A; B.");
    lacks(pe_engine_chart_json(e), "one new measurement"); /* weighted, as in the app */
    c = chart("sensitivity");
    c.equation = "y";
    c.curve = 2;
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &c));
    has(pe_engine_chart_json(e), "At B");
    pe_engine_free(e);
}

static void test_engine_chart_of_an_unsound_fit(void) {
    PeEngine *e = setup("y = a*b*x", LINE);
    start(e, "a", 1);
    start(e, "b", 1);
    TEST_ASSERT_TRUE(fit(e));
    const PeEngineChart c = chart("fit");
    TEST_ASSERT_NOT_NULL(pe_engine_chart(e, &c));
    has(pe_engine_chart_json(e), "\"description\":\"y against x, 1 curve. Not determined: ");
    pe_engine_free(e);
}

static void refuse_chart(PeEngineChart c, const char *fragment) {
    PeEngine *e = runs();
    TEST_ASSERT_TRUE(fit(e));
    TEST_ASSERT_NULL(pe_engine_chart(e, &c));
    const char *j = pe_engine_chart_json(e);
    first(j, "errors", fragment);
    has(j, "\"chart\":null");
    pe_engine_free(e);
}

static void test_engine_refuses_bad_charts(void) {
    PeEngineChart c = chart("pie");
    refuse_chart(c, "fit, equation, residuals or sensitivity");
    c = chart("fit");
    c.equation = "q";
    refuse_chart(c, "q is not an equation of this model. Its equations: g and y.");
    c.equation = "g";
    refuse_chart(c, "g is not measured");
    c = chart("fit");
    c.x_axis = "time";
    refuse_chart(c, "time is not an input of this model. Its inputs: x.");
    c = chart("sensitivity");
    c.curve = 3;
    refuse_chart(c, "curve");
    c = chart("fit");
    c.width = 5000;
    refuse_chart(c, "2000 pixels");

    PeEngine *e = setup("y = a*x", NULL); /* nothing to draw */
    fit(e);
    c = chart("fit");
    TEST_ASSERT_NULL(pe_engine_chart(e, &c));
    has(pe_engine_chart_json(e), "\"ok\":false");
    pe_engine_free(e);
}

static void test_engine_help(void) {
    TEST_ASSERT_EQUAL_STRING((const char *)pe_help_data_format, pe_engine_help("data-format"));
    TEST_ASSERT_EQUAL_STRING((const char *)pe_help_model_language, pe_engine_help("model-language"));
    TEST_ASSERT_NULL(pe_engine_help("else"));
}

void suite_engine(void) {
    RUN_TEST(test_engine_check_lists_roles);
    RUN_TEST(test_engine_check_without_data);
    RUN_TEST(test_engine_errors_are_located);
    RUN_TEST(test_engine_unknown_parameter);
    RUN_TEST(test_engine_notes_become_warnings);
    RUN_TEST(test_engine_equals_the_app);
    RUN_TEST(test_engine_unsound_fits_have_no_intervals);
    RUN_TEST(test_engine_summary_admits_weak_data);
    RUN_TEST(test_engine_weights_by_column);
    RUN_TEST(test_engine_fit_options);
    RUN_TEST(test_engine_predicts_the_textbook_line);
    RUN_TEST(test_engine_predicts_each_run);
    RUN_TEST(test_engine_refuses_bad_points);
    RUN_TEST(test_engine_unsound_predictions_have_no_limits);
    RUN_TEST(test_engine_bootstrap);
    RUN_TEST(test_engine_bootstrap_ways);
    RUN_TEST(test_engine_bootstrap_refuses);
    RUN_TEST(test_engine_draws_a_chart);
    RUN_TEST(test_engine_chart_of_an_unsound_fit);
    RUN_TEST(test_engine_refuses_bad_charts);
    RUN_TEST(test_engine_help);
}
