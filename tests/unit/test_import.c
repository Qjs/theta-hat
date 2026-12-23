#include "import.h"
#include "suites.h"
#include "unity.h"
#include <string.h>

static PeImport im;
static PeSession *s;
static const PeTable *table(void) {
    PeView v;
    pe_session_view(s, &v);
    return v.table;
}
static void begin(void) {
    memset(&im, 0, sizeof im);
    s = pe_session_new();
}
static void end(void) {
    pe_import_clear(&im);
    pe_session_free(s);
}
static void add(const char *name, const char *text) { pe_import_add(&im, name, text, strlen(text)); }

static void test_import_preview_changes_nothing(void) {
    begin();
    add("a.csv", "x,y\n1,2\n");
    add("b.csv", "x,y\n3,4\n");
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(0, im.problems.total);
    TEST_ASSERT_TRUE(im.files[1].ok && im.files[1].raw.nrow == 1);
    TEST_ASSERT_EQUAL_INT(0, table()->nrow);
    TEST_ASSERT_TRUE(pe_import_commit(&im, s));
    TEST_ASSERT_EQUAL_INT(2, table()->nrow);
    TEST_ASSERT_EQUAL_INT(0, im.n); /* done with */

    add("c.csv", "x,z\n3,4\n");
    im.append = true;
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(1, im.problems.total);
    TEST_ASSERT_FALSE(pe_import_commit(&im, s));
    TEST_ASSERT_EQUAL_INT(2, table()->nrow);
    im.append = false;
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(0, im.problems.total);
    TEST_ASSERT_EQUAL_INT(2, table()->nrow);
    end();
}

static void test_import_options_reread_the_file(void) {
    begin();
    add("a.csv", "x;y\n1,5;2,5\n");
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(PE_CELL_TEXT, im.files[0].raw.cells[0].kind);
    TEST_ASSERT_EQUAL_INT(1, im.notes.total); /* suggests decimal commas */
    im.options.decimal_comma = true;
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(0, im.notes.total);
    TEST_ASSERT_EQUAL_DOUBLE(1.5, im.files[0].raw.cells[0].num);
    end();
}

static void test_import_without_header(void) {
    begin();
    add("a.csv", "1,2\n3,4\n");
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(1, im.notes.total);
    im.options.first_row_is_data = true;
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(2, im.nnames);
    TEST_ASSERT_EQUAL_STRING("col1", im.names[0]);
    strcpy(im.names[0], "x");
    strcpy(im.names[1], "x");
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(1, im.problems.total);
    strcpy(im.names[1], "2nd");
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(1, im.problems.total);
    TEST_ASSERT_EQUAL_STRING("header-row", im.problems.items[0].help);
    strcpy(im.names[1], "y");
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(0, im.problems.total);
    TEST_ASSERT_TRUE(pe_import_commit(&im, s));
    TEST_ASSERT_EQUAL_STRING("y", table()->names[1]);
    TEST_ASSERT_EQUAL_INT(2, table()->nrow);
    end();
}

static void test_import_refuses_unread_files(void) {
    begin();
    pe_import_add(&im, "big.csv", NULL, 9u << 20);
    pe_import_add(&im, "gone.csv", NULL, 0);
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(2, im.problems.total);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(im.problems.items[0].msg, "8 MB"), im.problems.items[0].msg);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(im.problems.items[1].msg, "gone.csv could not be read"), im.problems.items[1].msg);
    TEST_ASSERT_FALSE(pe_import_commit(&im, s));
    pe_import_clear(&im);
    for (int i = 0; i < 40; i++) add("a.csv", "x\n1\n");
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(32, im.n);
    TEST_ASSERT_EQUAL_INT(1, im.problems.total);
    TEST_ASSERT_EQUAL_STRING("limits", im.problems.items[0].help);
    end();
}

static void test_import_notes_leftovers(void) {
    begin();
    add("a.csv", "x,y,,\n1,2,,\n,,,\n");
    pe_import_check(&im, table());
    TEST_ASSERT_EQUAL_INT(1, im.notes.total);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(im.notes.items[0].msg, "2 empty columns and 1 empty row"), im.notes.items[0].msg);
    end();
}

void suite_import(void) {
    RUN_TEST(test_import_preview_changes_nothing);
    RUN_TEST(test_import_options_reread_the_file);
    RUN_TEST(test_import_without_header);
    RUN_TEST(test_import_refuses_unread_files);
    RUN_TEST(test_import_notes_leftovers);
}
