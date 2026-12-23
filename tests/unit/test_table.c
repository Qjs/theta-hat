#include "core/table.h"
#include "helpers.h"
#include "suites.h"
#include "unity.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *run_of(const PeTable *t, int row) {
    int c = pe_table_column(t, "run");
    TEST_ASSERT_GREATER_OR_EQUAL_INT(0, c);
    return pe_table_text(t, row, c);
}

static void test_table_files_become_runs(void) {
    PeTable t = {0};
    PeDiags d;
    const char *names[] = {"dir/trial1.csv", "trial2.csv", "other/trial1.csv"};
    const char *texts[] = {"x,y\n1,2\n", "y,x\n4,3\n", "x,y\n5,6\n"};
    TEST_ASSERT_TRUE(import_csv(&t, false, &d, 3, names, texts));
    TEST_ASSERT_EQUAL_INT(3, t.nrow);
    TEST_ASSERT_EQUAL_STRING("trial1", run_of(&t, 0));
    TEST_ASSERT_EQUAL_STRING("trial2", run_of(&t, 1));
    TEST_ASSERT_EQUAL_STRING("trial1_2", run_of(&t, 2));
    /* Columns are matched by name, not position. */
    TEST_ASSERT_EQUAL_DOUBLE(3, pe_table_cell(&t, 1, pe_table_column(&t, "x"))->num);
    pe_table_free(&t);
}

static void test_table_delete_row(void) {
    PeTable t = {0};
    char where[80];
    import_one(&t, "x,y\n1,2\n3,4\n5,6\n");
    TEST_ASSERT_FALSE(pe_table_delete_row(&t, 3));
    TEST_ASSERT_FALSE(pe_table_delete_row(&t, -1));
    TEST_ASSERT_TRUE(pe_table_delete_row(&t, 1));
    TEST_ASSERT_EQUAL_INT(2, t.nrow);
    TEST_ASSERT_EQUAL_DOUBLE(1, pe_table_cell(&t, 0, 0)->num);
    TEST_ASSERT_EQUAL_DOUBLE(6, pe_table_cell(&t, 1, 1)->num);
    pe_table_where(&t, 1, where, sizeof where);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(where, "line 4"), where); /* still says where it came from */
    pe_table_free(&t);
}

static void test_table_single_file_has_no_added_run(void) {
    PeTable t = {0};
    import_one(&t, "x,y\n1,2\n");
    TEST_ASSERT_EQUAL_INT(-1, pe_table_column(&t, "run"));
    /* Adding a second file later names both. */
    PeDiags d;
    const char *name = "more.csv", *text = "x,y\n3,4\n";
    TEST_ASSERT_TRUE(import_csv(&t, true, &d, 1, &name, &text));
    TEST_ASSERT_EQUAL_STRING("data", run_of(&t, 0));
    TEST_ASSERT_EQUAL_STRING("more", run_of(&t, 1));
    pe_table_free(&t);
}

static void test_table_keeps_run_labels(void) {
    PeTable t = {0};
    PeDiags d;
    const char *names[] = {"a.csv", "b.csv"}, *texts[] = {"run,x\n01,2\nB,3\n", "x\n4\n"};
    TEST_ASSERT_TRUE(import_csv(&t, false, &d, 2, names, texts));
    TEST_ASSERT_EQUAL_STRING("01", run_of(&t, 0));
    TEST_ASSERT_EQUAL_STRING("B", run_of(&t, 1));
    TEST_ASSERT_EQUAL_STRING("b", run_of(&t, 2));
    pe_table_free(&t);
}

typedef struct {
    PeTable head;
    void *cells, *pool, *names, *files;
} Snapshot;
static Snapshot snap(const PeTable *t) {
    Snapshot s = {{0}, malloc(1 << 20), malloc(1 << 20), malloc(1 << 14), malloc(1 << 14)};
    s.head = *t;
    memcpy(s.cells, t->cells, (size_t)(t->ncol * t->nrow) * sizeof *t->cells);
    memcpy(s.pool, t->pool, (size_t)t->npool);
    memcpy(s.names, t->names, (size_t)t->ncol * sizeof *t->names);
    memcpy(s.files, t->files, (size_t)t->nfile * sizeof *t->files);
    return s;
}
static void same(Snapshot *s, const PeTable *t) {
    TEST_ASSERT_TRUE(s->head.ncol == t->ncol && s->head.nrow == t->nrow && s->head.nfile == t->nfile);
    TEST_ASSERT_TRUE(s->head.npool == t->npool && s->head.cells == t->cells && s->head.pool == t->pool);
    TEST_ASSERT_EQUAL_MEMORY(s->cells, t->cells, (size_t)(t->ncol * t->nrow) * sizeof *t->cells);
    TEST_ASSERT_EQUAL_MEMORY(s->pool, t->pool, (size_t)t->npool);
    TEST_ASSERT_EQUAL_MEMORY(s->names, t->names, (size_t)t->ncol * sizeof *t->names);
    TEST_ASSERT_EQUAL_MEMORY(s->files, t->files, (size_t)t->nfile * sizeof *t->files);
    free(s->cells);
    free(s->pool);
    free(s->names);
    free(s->files);
}

static void test_table_refusals_change_nothing(void) {
    PeTable t = {0};
    PeDiags d;
    import_one(&t, "x,y\n1,2\n3,4\n");
    Snapshot s = snap(&t);
    const char *name = "b.csv", *text = "x,z\n1,2\n";
    TEST_ASSERT_FALSE(import_csv(&t, true, &d, 1, &name, &text));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "z"), d.items[0].msg);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "y"), d.items[0].msg);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "b.csv"), d.items[0].msg);
    TEST_ASSERT_EQUAL_STRING("several-files", d.items[0].help);
    same(&s, &t);

    char *big = malloc(50000);
    strcpy(big, "x,y\n");
    for (int i = 0; i < 9999; i++) strcpy(big + 4 + 4 * i, "1,2\n");
    s = snap(&t);
    const char *b = big;
    TEST_ASSERT_FALSE(import_csv(&t, true, &d, 1, &name, &b));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(d.items[0].msg, "10000"), d.items[0].msg);
    same(&s, &t);
    free(big);
    pe_table_free(&t);
}

static void test_table_replace_drops_old_rows(void) {
    PeTable t = {0};
    import_one(&t, "x,y\n1,2\n3,4\n");
    import_one(&t, "a\n9\n");
    TEST_ASSERT_EQUAL_INT(1, t.nrow);
    TEST_ASSERT_EQUAL_INT(1, t.nfile);
    TEST_ASSERT_EQUAL_STRING("a", t.names[0]);
    pe_table_free(&t);
}

static void test_table_typing(void) {
    PeTable t = {0};
    TEST_ASSERT_TRUE(pe_table_add_column(&t, "x"));
    TEST_ASSERT_FALSE(pe_table_add_column(&t, "x"));
    TEST_ASSERT_FALSE(pe_table_add_column(&t, "2x"));
    TEST_ASSERT_EQUAL_INT(0, pe_table_add_row(&t));
    TEST_ASSERT_TRUE(pe_table_add_column(&t, "y"));
    TEST_ASSERT_EQUAL_INT(PE_CELL_BLANK, pe_table_cell(&t, 0, 1)->kind);
    TEST_ASSERT_TRUE(pe_table_set_cell(&t, 0, 1, " 2.5 "));
    TEST_ASSERT_EQUAL_DOUBLE(2.5, pe_table_cell(&t, 0, 1)->num);
    TEST_ASSERT_TRUE(pe_table_set_cell(&t, 0, 0, "oops"));
    TEST_ASSERT_EQUAL_INT(PE_CELL_TEXT, pe_table_cell(&t, 0, 0)->kind);
    TEST_ASSERT_EQUAL_STRING("oops", pe_table_text(&t, 0, 0));
    TEST_ASSERT_FALSE(pe_table_set_cell(&t, 1, 0, "1"));
    for (int i = 1; i < PE_MAX_ROWS; i++) TEST_ASSERT_EQUAL_INT(i, pe_table_add_row(&t));
    TEST_ASSERT_EQUAL_INT(-1, pe_table_add_row(&t));
    TEST_ASSERT_EQUAL_STRING("oops", pe_table_text(&t, 0, 0));
    pe_table_free(&t);
}

void suite_table(void) {
    RUN_TEST(test_table_files_become_runs);
    RUN_TEST(test_table_delete_row);
    RUN_TEST(test_table_single_file_has_no_added_run);
    RUN_TEST(test_table_keeps_run_labels);
    RUN_TEST(test_table_refusals_change_nothing);
    RUN_TEST(test_table_replace_drops_old_rows);
    RUN_TEST(test_table_typing);
}
