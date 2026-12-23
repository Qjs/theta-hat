#include "core/bind.h"
#include "helpers.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <stdio.h>
#include <string.h>

static bool bind(const char *model, const PeTable *t, PeDataset *s, PeDiags *d) {
    PeProgram p;
    PeModel m;
    const char *cols[16];
    for (int i = 0; i < t->ncol; i++) cols[i] = t->names[i];
    pe_diag_clear(d);
    bool ok = pe_parse(model, strlen(model), &p, d) && pe_model_build(&p, cols, t->ncol, &m, d, NULL);
    TEST_ASSERT_TRUE_MESSAGE(ok, d->n ? d->items[0].msg : model);
    ok = pe_bind(&m, t, s, d);
    pe_model_free(&m);
    pe_program_free(&p);
    return ok;
}

static void test_bind_collects_numbers(void) {
    PeTable t = {0};
    PeDataset s;
    PeDiags d;
    import_one(&t, "run,notes,y,x,z\nA,first,1,10,5\nB,hm?,,20,6\nA,,3,30,7\n");
    TEST_ASSERT_TRUE_MESSAGE(bind("y = a*x\nz = b*x", &t, &s, &d), d.n ? d.items[0].msg : "");
    TEST_ASSERT_EQUAL_INT(3, s.nrow);
    TEST_ASSERT_EQUAL_INT(5, s.nobs);
    TEST_ASSERT_EQUAL_INT(2, s.nrun);
    TEST_ASSERT_EQUAL_STRING("B", s.run_names[1]);
    TEST_ASSERT_EQUAL_INT(0, s.row_run[2]);
    TEST_ASSERT_EQUAL_DOUBLE(20, s.in[1]);
    TEST_ASSERT_EQUAL_INT(1, s.skipped[0] + s.skipped[1]);
    f64 sum = 0;
    for (int i = 0; i < s.nobs; i++) {
        sum += s.obs_y[i];
        TEST_ASSERT_EQUAL_DOUBLE(1, s.obs_w[i]);
    }
    TEST_ASSERT_EQUAL_DOUBLE(22, sum);
    pe_dataset_free(&s);
    pe_table_free(&t);
}

static void refuse(const char *csv, const char *model, const char *want, const char *help) {
    PeTable t = {0};
    PeDataset s;
    PeDiags d;
    const char *name = "trial2.csv";
    TEST_ASSERT_TRUE(import_csv(&t, false, &d, 1, &name, &csv));
    TEST_ASSERT_FALSE_MESSAGE(bind(model, &t, &s, &d), want);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, want), d.items[0].msg);
    TEST_ASSERT_EQUAL_STRING(help, d.items[0].help);
    TEST_ASSERT_NULL(s.in);
    pe_table_free(&t);
}

static void test_bind_refusals(void) {
    refuse("x,y\n1,2\n2,12.3.4\n", "y = a*x", "trial2.csv line 3, column y: \"12.3.4\" is not a number", "numbers");
    refuse("x,y\nNaN,2\n", "y = a*x", "column x: \"NaN\" is not a number", "numbers");
    refuse("x,y\n\"1,5\",2\n", "y = a*x", "decimal comma", "decimal-commas");
    refuse("x,y\n,2\n", "y = a*x", "column x is blank", "blanks");
    refuse("run,x,y\n,1,2\n", "y = a*x", "column run is blank", "run");
    refuse("x,y,w\n1,2,0\n", "y = a*x\nobjective least_squares weights w", "must be greater than 0", "numbers");
    refuse("x,y\n1,<2\n", "y = a*x", "values beyond a limit are not supported yet", "numbers");
    refuse("x,y\n1,\n", "y = a*x", "no measured values", "blanks");
    refuse("x,y\n1,2\n", "z = a*x", "No column matches an equation. Columns: x, y. Equations: z.", "header-row");
}

static void test_bind_ignores_unused_columns(void) {
    PeTable t = {0};
    PeDataset s;
    PeDiags d;
    import_one(&t, "x,y,notes\n1,2,12.3.4\n");
    TEST_ASSERT_TRUE(bind("y = a*x", &t, &s, &d));
    pe_dataset_free(&s);
    pe_table_free(&t);
}

static void test_bind_lists_twenty_and_counts_all(void) {
    char csv[1000] = "x,y\n";
    for (int i = 0; i < 25; i++) strcat(csv, "1,bad\n");
    PeTable t = {0};
    PeDataset s;
    PeDiags d;
    import_one(&t, csv);
    TEST_ASSERT_FALSE(bind("y = a*x", &t, &s, &d));
    TEST_ASSERT_EQUAL_INT(20, d.n);
    TEST_ASSERT_EQUAL_INT(25, d.total);
    TEST_ASSERT_EQUAL_INT(2, d.items[1].line);
    TEST_ASSERT_EQUAL_INT(2, d.items[1].col);
    pe_table_free(&t);
}

static void test_bind_typed_rows_have_no_file(void) {
    PeTable t = {0};
    PeDataset s;
    PeDiags d;
    pe_table_add_column(&t, "x");
    pe_table_add_column(&t, "y");
    pe_table_add_row(&t);
    pe_table_set_cell(&t, 0, 0, "abc");
    pe_table_set_cell(&t, 0, 1, "1");
    TEST_ASSERT_FALSE(bind("y = a*x", &t, &s, &d));
    TEST_ASSERT_EQUAL_STRING_LEN("Row 1, column x: \"abc\" is not a number", d.items[0].msg, 38);
    pe_table_free(&t);
}

static void test_bind_per_run_needs_a_run_column(void) {
    refuse("Run #,x,y\n1,1,2\n2,2,3\n", "y = a*x + b\nper_run b", "b is set per run, but there is no column named run", "run");
}

static void test_bind_keeps_long_run_names_apart(void) {
    PeTable t = {0};
    PeDataset s;
    PeDiags d;
    import_one(&t, "run,x,y\n"
                   "\"Fermentation at pH 7.0 with standard medium, 37 C, 200 rpm, batch number 1\",1,2\n"
                   "\"Fermentation at pH 7.0 with standard medium, 37 C, 200 rpm, batch number 2\",1,3\n"
                   "\"Fermentation at pH 7.0 with standard medium, 37 C, 200 rpm, batch number 1\",2,4\n");
    TEST_ASSERT_TRUE(bind("y = a*x + b\nper_run b", &t, &s, &d));
    TEST_ASSERT_EQUAL_INT(2, s.nrun);
    TEST_ASSERT_EQUAL_INT(0, s.row_run[2]);
    TEST_ASSERT_TRUE_MESSAGE(strcmp(s.run_names[0], s.run_names[1]) != 0, s.run_names[0]);
    TEST_ASSERT_TRUE(strlen(s.run_names[0]) < PE_NAME_CAP);
    pe_dataset_free(&s);
    pe_table_free(&t);
}

void suite_bind(void) {
    RUN_TEST(test_bind_collects_numbers);
    RUN_TEST(test_bind_refusals);
    RUN_TEST(test_bind_ignores_unused_columns);
    RUN_TEST(test_bind_lists_twenty_and_counts_all);
    RUN_TEST(test_bind_typed_rows_have_no_file);
    RUN_TEST(test_bind_per_run_needs_a_run_column);
    RUN_TEST(test_bind_keeps_long_run_names_apart);
}
