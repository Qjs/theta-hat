#include "examples.h"
#include "helpers.h"
#include "q_util.h"
#include "session.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Column of an example's params.csv for one parameter. */
static f64 param_value(const PeExample *e, const char *name, const char *column) {
    PeTable t = {0};
    import_one(&t, (const char *)e->params);
    f64 v = NAN;
    for (int r = 0; r < t.nrow; r++)
        if (!strcmp(pe_table_text(&t, r, 0), name)) v = pe_table_cell(&t, r, pe_table_column(&t, column))->num;
    pe_table_free(&t);
    TEST_ASSERT_TRUE_MESSAGE(isfinite(v), name);
    return v;
}

static void test_examples_fit(void) {
    TEST_ASSERT_EQUAL_INT(4, pe_example_count());
    PeSession *s = pe_session_new();
    for (int i = 0; i < pe_example_count(); i++) {
        const char *title = pe_example_title(i), *why = "";
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(title, "(synthetic data)"), title);
        TEST_ASSERT_TRUE_MESSAGE(title[0] != '#' && !strchr(title, '\n'), title);
        TEST_ASSERT_TRUE_MESSAGE(pe_session_load_example(s, i), title);
        TEST_ASSERT_TRUE_MESSAGE(pe_session_can_fit(s, &why), why);
        TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
        for (int k = 0; k < 1000; k++) pe_session_tick(s, 5);
        PeView v;
        pe_session_view(s, &v);
        TEST_ASSERT_EQUAL_INT_MESSAGE(PE_FIT_CONVERGED, v.fit_status, v.note);
        TEST_ASSERT_TRUE_MESSAGE(v.stats->intervals_ok, v.stats->why_not);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, v.warnings->total + v.hints->total + v.data_errors->total, title);
        const PeProblem p = {v.model, v.tape, v.data};
        for (int k = 0; k < pe_problem_nfree(&p); k++) {
            int run;
            const int slot = pe_problem_slot(&p, k, &run);
            if (run >= 0) continue; /* true values differ by run; see examples/README.md */
            const char *name = v.model->sym[v.model->param_sym[slot]].name;
            TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(4 * v.stats->se[k], param_value(&pe_examples[i], name, "true"), v.params[k], name);
        }
    }
    pe_session_free(s);
}

static void test_examples_recover_truth_without_noise(void) {
    for (int i = 0; i < pe_example_count(); i++) {
        const PeExample *e = &pe_examples[i];
        Case c;
        case_open(&c, (const char *)e->model, (const char *)e->data);
        const int n = pe_problem_nfree(&c.p);
        f64 truth[64], start[64];
        for (int k = 0; k < n; k++) {
            int run;
            const char *name = c.model.sym[c.model.param_sym[pe_problem_slot(&c.p, k, &run)]].name;
            truth[k] = param_value(e, name, "true") + (run > 0 ? 0.2 * run : 0);
            start[k] = param_value(e, name, "start");
        }
        f64 *work = malloc(pe_predict_work(&c.p) * sizeof *work);
        TEST_ASSERT_TRUE(pe_predict(&c.p, truth, c.data.obs_y, NULL, work, NULL));
        free(work);
        PeDiags d;
        pe_diag_clear(&d);
        PeFit *f = pe_fit_begin(&c.p, start, NULL, NULL, NULL, &d);
        TEST_ASSERT_EQUAL_INT_MESSAGE(PE_FIT_CONVERGED, pe_fit_step(f, 1000), e->file);
        for (int k = 0; k < n; k++)
            TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-6 * fabs(truth[k]), truth[k], pe_fit_params(f)[k], e->file);
        pe_fit_free(f);
        case_close(&c);
    }
}

void suite_examples(void) {
    RUN_TEST(test_examples_fit);
    RUN_TEST(test_examples_recover_truth_without_noise);
}
