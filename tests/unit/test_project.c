#include "project.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static PeView view(const PeSession *s) {
    PeView v;
    pe_session_view(s, &v);
    return v;
}
static void load(PeSession *s, const char *csv, bool decimal_comma) {
    PeRawTable raw;
    PeDiags d;
    const char *name = "data.csv";
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE(pe_csv_read(csv, strlen(csv), name, &(PeCsvOptions){0, decimal_comma, false}, &raw, &d));
    TEST_ASSERT_TRUE(pe_session_import(s, &raw, &name, 1, &(PeImportOptions){false, false}, &d));
    pe_raw_free(&raw);
}
static PeParamRow *row(PeSession *s, const char *name) {
    for (int i = 0; i < pe_session_nparam(s); i++)
        if (!strcmp(pe_session_param(s, i)->name, name)) return pe_session_param(s, i);
    TEST_FAIL_MESSAGE(name);
    return NULL;
}
static void fit(PeSession *s) {
    TEST_ASSERT_TRUE_MESSAGE(pe_session_fit(s, NULL), view(s).note);
    for (int i = 0; i < 1000 && view(s).fit_status == PE_FIT_RUNNING; i++) pe_session_tick(s, 5);
}
static char *write(const PeSession *s) {
    PeDiags d;
    pe_diag_clear(&d);
    char *text = pe_project_write(s, &d);
    TEST_ASSERT_NOT_NULL_MESSAGE(text, d.n ? d.items[0].msg : "no text and no message");
    return text;
}
static void open_text(PeSession *s, const char *text) {
    PeProject p = {0};
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_TRUE_MESSAGE(pe_project_read(&p, "a.theta", text, strlen(text), &d), d.n ? d.items[0].msg : "no message");
    TEST_ASSERT_EQUAL_INT(0, d.total);
    TEST_ASSERT_TRUE(pe_project_open(&p, s));
    TEST_ASSERT_NULL(p.text);
}
/* Write s and open that in a new session. */
static PeSession *again(const PeSession *s) {
    char *text = write(s), *twice;
    PeSession *t = pe_session_new();
    open_text(t, text);
    twice = write(t);
    TEST_ASSERT_EQUAL_STRING(text, twice); /* nothing is lost or added on the way */
    free(text);
    free(twice);
    return t;
}
static void same_table(const PeSession *a, const PeSession *b) {
    const PeTable *x = view(a).table, *y = view(b).table;
    TEST_ASSERT_EQUAL_INT(x->ncol, y->ncol);
    TEST_ASSERT_EQUAL_INT(x->nrow, y->nrow);
    for (int c = 0; c < x->ncol; c++) TEST_ASSERT_EQUAL_STRING(x->names[c], y->names[c]);
    for (int i = 0; i < x->ncol * x->nrow; i++) {
        TEST_ASSERT_EQUAL_INT(x->cells[i].kind, y->cells[i].kind);
        TEST_ASSERT_TRUE(x->cells[i].num == y->cells[i].num); /* to the last bit */
    }
}
static PeSession *line_session(void) {
    PeSession *s = pe_session_new();
    load(s, "x,y\n1,3.1\n2,4.9\n3,7.2\n4,8.8\n5,11.1\n", false);
    pe_session_set_text(s, "# a line\ny = a*x + b\n");
    row(s, "a")->start = 1.0 / 3;
    row(s, "b")->start = 0;
    row(s, "b")->lo = -5;
    pe_session_params_changed(s, true);
    return s;
}

static void test_project_keeps_the_work(void) {
    PeSession *s = line_session();
    pe_session_set_level(s, 0.9);
    pe_session_set_boot_options(s, &(PeBootOptions){PE_BOOT_ROW, 10000, 42});
    PeSession *t = again(s);
    TEST_ASSERT_EQUAL_STRING("# a line\ny = a*x + b\n", pe_session_text(t));
    same_table(s, t);
    TEST_ASSERT_TRUE(row(t, "a")->start == 1.0 / 3);
    TEST_ASSERT_TRUE(row(t, "a")->lo == -INFINITY && row(t, "a")->hi == INFINITY);
    TEST_ASSERT_TRUE(row(t, "b")->lo == -5);
    const PeView v = view(t);
    TEST_ASSERT_TRUE(v.level == 0.9);
    TEST_ASSERT_EQUAL_INT(PE_BOOT_ROW, v.boot_options.method);
    TEST_ASSERT_EQUAL_INT(10000, v.boot_options.refits);
    TEST_ASSERT_TRUE(v.boot_options.seed == 42);
    TEST_ASSERT_NULL(v.params);
    TEST_ASSERT_EQUAL_STRING("", v.saved_note);
    TEST_ASSERT_TRUE(pe_session_can_fit(t, NULL));
    pe_session_free(s);
    pe_session_free(t);
}

/* Text that could be taken for a part of the file, and cells a plain CSV would change. */
static void test_project_keeps_odd_text(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "[data]\n\\[model]\n  [end]\ny = a*x\n\n\n");
    load(s, "run;x;y\n\"a, \"\"b\"\"\";1,5;1.500\n[end];<0,5;NA\n;;\"two\nlines\"\nz;3;\xC3\xA9\n", true);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(0, pe_session_add_row(s)); /* an empty row at the end */
    PeSession *t = again(s);
    TEST_ASSERT_EQUAL_STRING(pe_session_text(s), pe_session_text(t));
    same_table(s, t);
    const PeTable *b = view(t).table;
    TEST_ASSERT_EQUAL_STRING("a, \"b\"", pe_table_text(b, 0, 0));
    TEST_ASSERT_TRUE(pe_table_cell(b, 0, 1)->num == 1.5);
    TEST_ASSERT_EQUAL_STRING("'1.500", pe_table_text(b, 0, 2)); /* not read as a number before, so not now */
    TEST_ASSERT_EQUAL_STRING("[end]", pe_table_text(b, 1, 0));
    TEST_ASSERT_EQUAL_STRING("two\nlines", pe_table_text(b, 2, 2));
    pe_session_free(s);
    pe_session_free(t);

    s = pe_session_new(); /* one column with an empty cell */
    TEST_ASSERT_TRUE(pe_session_add_column(s, "x"));
    pe_session_add_row(s);
    t = again(s);
    same_table(s, t);
    pe_session_free(s);
    pe_session_free(t);

    s = pe_session_new(); /* nothing at all */
    t = again(s);
    TEST_ASSERT_EQUAL_STRING("", pe_session_text(t));
    pe_session_free(s);
    pe_session_free(t);
}

/* Start values belong to names, so they survive a model that has an error now. */
static void test_project_keeps_starts_of_a_broken_model(void) {
    PeSession *s = line_session();
    pe_session_set_text(s, "y = a*x + ");
    PeSession *t = again(s), *u = again(t);
    TEST_ASSERT_NULL(view(u).model);
    pe_session_set_text(u, "y = a*x + b");
    TEST_ASSERT_TRUE(row(u, "a")->start == 1.0 / 3);
    TEST_ASSERT_TRUE(row(u, "b")->lo == -5);
    pe_session_free(s);
    pe_session_free(t);
    pe_session_free(u);
}

static void test_project_replaces_everything(void) {
    PeSession *s = line_session(), *t = pe_session_new();
    fit(s);
    TEST_ASSERT_EQUAL_INT(1, view(s).compared->n);
    load(t, "u,v\n1,2\n2,3\n3,5\n", false);
    pe_session_set_text(t, "v = a*u");
    char *text = write(t);
    open_text(s, text);
    TEST_ASSERT_NULL(view(s).params);
    TEST_ASSERT_EQUAL_INT(0, view(s).compared->n);
    TEST_ASSERT_TRUE(isnan(row(s, "a")->start)); /* the other project's a is another a */
    free(text);
    pe_session_free(s);
    pe_session_free(t);
}

static void test_project_compares_a_new_fit(void) {
    PeSession *s = line_session();
    fit(s);
    PeSession *t = again(s); /* saving again before fitting keeps them too */
    TEST_ASSERT_NULL(view(t).params);
    TEST_ASSERT_NOT_NULL(strstr(view(t).saved_note, "Fit to work out the results again"));
    fit(t);
    TEST_ASSERT_NOT_NULL(strstr(view(t).saved_note, "match the ones saved"));
    TEST_ASSERT_FALSE(view(t).saved_differs);
    pe_session_edit_cell(t, 0, 1, "3.2"); /* other data: nothing to compare any more */
    TEST_ASSERT_EQUAL_STRING("", view(t).saved_note);
    pe_session_free(t);
    pe_session_free(s);

    s = pe_session_new();
    open_text(s, "Theta-hat project 1\n[model]\ny = a*x\n[data]\nx,y\n1,2.1\n2,3.9\n3,6.2\n[parameters]\nname,start,lower,upper\n"
                 "a,1,,\n[results]\nname,run,estimate,standard_error\na,,5,0.1\n[end]\n");
    fit(s);
    TEST_ASSERT_TRUE(view(s).saved_differs);
    TEST_ASSERT_NOT_NULL(strstr(view(s).saved_note, "a was 5 "));
    pe_session_free(s);
}

static void test_project_with_runs(void) {
    PeSession *s = pe_session_new();
    load(s, "run,x,y\np,1,2.1\np,2,3.9\np,3,6.2\nq,1,3.2\nq,2,5.1\nq,3,6.9\n", false);
    pe_session_set_text(s, "y = a*x + b\nper_run b");
    row(s, "a")->start = row(s, "b")->start = 1;
    pe_session_params_changed(s, false);
    fit(s);
    PeSession *t = again(s);
    fit(t);
    TEST_ASSERT_FALSE(view(t).saved_differs);
    TEST_ASSERT_NOT_NULL(strstr(view(t).saved_note, "match"));
    pe_session_free(s);
    pe_session_free(t);
}

#define HEAD "Theta-hat project 1\n"
static void refused(const char *text, const char *message) {
    PeProject p = {0};
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE_MESSAGE(pe_project_read(&p, "a.theta", text, strlen(text), &d), text);
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, d.n, text);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, message), d.items[0].msg);
    TEST_ASSERT_EQUAL_STRING("project-files", d.items[0].help);
    TEST_ASSERT_TRUE(!p.text && !p.rows && !p.saved && !p.table.cells);
}

static void test_project_refuses_what_it_cannot_read(void) {
    refused("", "a.theta is not a Theta-hat project");
    refused("x,y\n1,2\n", "is not a Theta-hat project");
    refused("Theta-hat project 2\n[end]\n", "newer version of Theta-hat");
    refused("Theta-hat project 0\n[end]\n", "is not a Theta-hat project");
    refused(HEAD "[model]\ny = a*x\n", "incomplete");
    refused(HEAD "y = a*x\n[end]\n", "line 2");
    refused(HEAD "[modle]\n[end]\n", "line 2: [modle] is not a part");
    refused(HEAD "[model]\n[model]\n[end]\n", "line 3: there is a second [model]");
    refused(HEAD "[data]\nx,y\n1\n[end]\n", "line 4 has 1 value, but there are 2 columns");
    refused(HEAD "[data]\nx,x\n1,2\n[end]\n", "line 3: two columns are named x");
    refused(HEAD "[data]\nx,2y\n1,2\n[end]\n", "\"2y\" cannot be a column name");
    refused(HEAD "[data]\nx\n\"1\n[end]\n", "never closed");
    refused(HEAD "[parameters]\nname,lower\n[end]\n", "name,start,lower,upper");
    refused(HEAD "[parameters]\nname,start,lower,upper\na,1,x,\n[end]\n", "line 4: \"x\" is not a number");
    refused(HEAD "[parameters]\nname,start,lower,upper\na,1,,\na,2,,\n[end]\n", "line 5: a is listed twice");
    refused(HEAD "[parameters]\nname,start,lower,upper\n1a,1,,\n[end]\n", "\"1a\" cannot be a parameter name");
    refused(HEAD "[settings]\nlevel = 0.5\n[end]\n", "0.8, 0.9, 0.95 or 0.99");
    refused(HEAD "[settings]\nbootstrap = all\n[end]\n", "auto, rows or runs");
    refused(HEAD "[settings]\nrefits = 7\n[end]\n", "500, 2000 or 10000");
    refused(HEAD "[settings]\nseed = -1\n[end]\n", "whole number");
    refused(HEAD "[settings]\ncolour = red\n[end]\n", "line 3: \"colour\" is not a setting");
    refused(HEAD "[results]\nname,run,estimate,standard_error\na,,1\n[end]\n", "line 4");

    PeProject p = {0};
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE(pe_project_read(&p, "a.theta", NULL, 9000000, &d));
    TEST_ASSERT_NOT_NULL(strstr(d.items[0].msg, "larger than 8 MB"));
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE(pe_project_read(&p, "a.theta", NULL, 0, &d));
    TEST_ASSERT_NOT_NULL(strstr(d.items[0].msg, "could not be read"));
    pe_diag_clear(&d);
    TEST_ASSERT_FALSE(pe_project_read(&p, "a.theta", HEAD "[end]\0x", sizeof HEAD "[end]\0x", &d));
}

/* However a file was damaged, it is read or refused, never more. */
static void test_project_survives_damage(void) {
    PeSession *s = line_session();
    fit(s);
    char *text = write(s);
    const size_t n = strlen(text);
    for (size_t i = 0; i < n; i++) {
        PeProject p = {0};
        PeDiags d;
        pe_diag_clear(&d);
        if (i + 1 < n) TEST_ASSERT_FALSE(pe_project_read(&p, "a.theta", text, i, &d)); /* cut off anywhere */
        const char was = text[i];
        for (const char *c = "\",[\n\\x"; *c; c++) {
            text[i] = *c;
            pe_diag_clear(&d);
            const bool ok = pe_project_read(&p, "a.theta", text, n, &d);
            TEST_ASSERT_EQUAL_INT(ok, d.total == 0);
            pe_project_free(&p);
        }
        text[i] = was;
    }
    free(text);
    pe_session_free(s);
}

/* As an editor on Windows may leave it, with a remark at the top and parts left out. */
static void test_project_written_by_hand(void) {
    PeSession *s = pe_session_new();
    open_text(s, "\xEF\xBB\xBFTheta-hat project 1\r\n# my remark\r\n\r\n[data]\r\nx, y\r\n1, 2\r\n\r\n2, 4\r\n[model]\r\ny = a*x\r\n[end]\r\n\r\n");
    TEST_ASSERT_EQUAL_STRING("y = a*x", pe_session_text(s));
    TEST_ASSERT_EQUAL_INT(2, view(s).table->nrow);
    TEST_ASSERT_TRUE(pe_table_cell(view(s).table, 1, 1)->num == 4);
    TEST_ASSERT_TRUE(view(s).level == 0.95);
    pe_session_free(s);
}

static void test_project_names(void) {
    TEST_ASSERT_TRUE(pe_project_name("a.theta") && pe_project_name("A.THETA"));
    TEST_ASSERT_FALSE(pe_project_name("a.csv") || pe_project_name("theta") || pe_project_name("a.theta.csv"));
}

static void test_project_examples_come_back(void) {
    for (int i = 0; i < pe_example_count(); i++) {
        PeSession *s = pe_session_new();
        TEST_ASSERT_TRUE(pe_session_load_example(s, i));
        fit(s);
        PeSession *t = again(s);
        fit(t);
        TEST_ASSERT_FALSE_MESSAGE(view(t).saved_differs, view(t).saved_note);
        TEST_ASSERT_TRUE(view(s).sse == view(t).sse);
        pe_session_free(s);
        pe_session_free(t);
    }
}

void suite_project(void) {
    RUN_TEST(test_project_keeps_the_work);
    RUN_TEST(test_project_keeps_odd_text);
    RUN_TEST(test_project_keeps_starts_of_a_broken_model);
    RUN_TEST(test_project_replaces_everything);
    RUN_TEST(test_project_compares_a_new_fit);
    RUN_TEST(test_project_with_runs);
    RUN_TEST(test_project_refuses_what_it_cannot_read);
    RUN_TEST(test_project_survives_damage);
    RUN_TEST(test_project_written_by_hand);
    RUN_TEST(test_project_names);
    RUN_TEST(test_project_examples_come_back);
}
