#include "core/plotdata.h"
#include "helpers.h"
#include "suites.h"
#include "unity.h"
#include <stdio.h>
#include <string.h>

static PeSeries s[12];
static int total;
static int series(const Case *c, const char *eq, const char *input) {
    return pe_plot_series(&c->data, &c->model, pe_model_find(&c->model, eq)->slot, pe_model_find(&c->model, input)->slot, s, 12, &total);
}

static void test_series_one_input(void) {
    Case c;
    case_open(&c, "y = a*x + b", "x,y\n3,2\n1,3\n2,5\n");
    TEST_ASSERT_EQUAL_INT(1, series(&c, "y", "x"));
    TEST_ASSERT_EQUAL_INT(1, total);
    TEST_ASSERT_EQUAL_STRING("", s[0].label);
    TEST_ASSERT_EQUAL_DOUBLE(1, s[0].from);
    TEST_ASSERT_EQUAL_DOUBLE(3, s[0].to);
    case_close(&c);
}

static void test_series_split_by_other_inputs(void) {
    Case c;
    case_open(&c, "y = a*x + b*temp + c*p", "x,temp,p,y\n1,20,5,2\n2,20,5,3\n1,30,5,4\n2,30,5,5\n4,40,5,6\n");
    TEST_ASSERT_EQUAL_INT(3, series(&c, "y", "x"));
    TEST_ASSERT_EQUAL_STRING("temp = 20", s[0].label); /* p never differs */
    TEST_ASSERT_EQUAL_STRING("temp = 40", s[2].label);
    TEST_ASSERT_EQUAL_DOUBLE(30, s[1].held[pe_model_find(&c.model, "temp")->slot]);
    TEST_ASSERT_TRUE(pe_plot_series_has(&c.data, &s[1], 3));
    TEST_ASSERT_FALSE(pe_plot_series_has(&c.data, &s[1], 1));
    TEST_ASSERT_EQUAL_DOUBLE(2, s[0].to);
    TEST_ASSERT_EQUAL_DOUBLE(1, s[2].from); /* a single point still gets a curve */
    TEST_ASSERT_EQUAL_DOUBLE(4, s[2].to);
    case_close(&c);
}

static void test_series_split_by_run(void) {
    Case c;
    case_open(&c, "y = a*x + b\nper_run b", "run,x,y\nmon,1,2\nmon,2,3\ntue,1,2.5\ntue,2,3.5\n");
    TEST_ASSERT_EQUAL_INT(2, series(&c, "y", "x"));
    TEST_ASSERT_EQUAL_STRING("mon", s[0].label);
    TEST_ASSERT_EQUAL_STRING("tue", s[1].label);
    TEST_ASSERT_EQUAL_INT(1, s[1].run);
    case_close(&c);
    case_open(&c, "y = a*x + b*t\nper_run b", "run,t,x,y\nmon,5,1,2\nmon,5,2,3\ntue,6,1,2.5\ntue,6,2,3.5\n");
    TEST_ASSERT_EQUAL_INT(2, series(&c, "y", "x"));
    TEST_ASSERT_EQUAL_STRING("tue, t = 6", s[1].label);
    case_close(&c);
}

static void test_series_ignores_what_does_not_matter(void) {
    Case c;
    case_open(&c, "y = a - x/g\ng = b*exp(-c*t)", "run,t,x,y\nr1,1,1,2\nr1,1,2,3\nr2,2,1,2.5\nr2,2,2,3.5\n");
    TEST_ASSERT_EQUAL_INT(1, series(&c, "g", "t")); /* neither x nor the run changes g */
    TEST_ASSERT_TRUE(s[0].any_run);
    TEST_ASSERT_EQUAL_DOUBLE(2, s[0].to);
    TEST_ASSERT_EQUAL_INT(2, series(&c, "y", "x")); /* measured: runs stay apart to show their data */
    TEST_ASSERT_EQUAL_STRING("r2, t = 2", s[1].label);
    case_close(&c);
}

static void test_series_uses_measured_rows(void) {
    Case c;
    case_open(&c, "y = a*x + b*t\nw = c*x*t", "t,x,y,w\n1,1,2,\n1,2,3,\n2,1,,4\n2,2,,5\n");
    TEST_ASSERT_EQUAL_INT(1, series(&c, "y", "x"));
    TEST_ASSERT_EQUAL_DOUBLE(1, s[0].held[pe_model_find(&c.model, "t")->slot]);
    case_close(&c);
}

static void test_series_limit(void) {
    char csv[1000] = "x,t,y\n";
    for (int i = 0; i < 20; i++) sprintf(csv + strlen(csv), "1,%d,2\n2,%d,3\n", i, i);
    Case c;
    case_open(&c, "y = a*x + b*t", csv);
    TEST_ASSERT_EQUAL_INT(12, series(&c, "y", "x"));
    TEST_ASSERT_EQUAL_INT(20, total);
    case_close(&c);
}

static void test_histogram(void) {
    f64 v[1000];
    PeHistogram h;
    for (int i = 0; i < 1000; i++) v[i] = i * 0.001;
    TEST_ASSERT_TRUE(pe_histogram(v, 1000, &h));
    TEST_ASSERT_TRUE(h.bins >= 8 && h.bins <= PE_MOST_BINS && h.outside == 0);
    int sum = 0;
    for (int i = 0; i < h.bins; i++) {
        sum += h.count[i];
        TEST_ASSERT_INT_WITHIN(1, 1000 / h.bins, h.count[i]); /* evenly spread values make a flat top */
    }
    TEST_ASSERT_EQUAL_INT(1000, sum);
    TEST_ASSERT_TRUE(h.from <= v[0] && h.from + h.bins * h.width >= v[999]);
    v[999] = 1e6; /* one refit that ran away */
    TEST_ASSERT_TRUE(pe_histogram(v, 1000, &h));
    TEST_ASSERT_EQUAL_INT(1, h.outside);
    TEST_ASSERT_TRUE(h.from + h.bins * h.width < 5);
    for (int i = 0; i < 1000; i++) v[i] = 3;
    TEST_ASSERT_FALSE(pe_histogram(v, 1000, &h));
    TEST_ASSERT_FALSE(pe_histogram(v, 1, &h));
}

void suite_plotdata(void) {
    RUN_TEST(test_histogram);
    RUN_TEST(test_series_one_input);
    RUN_TEST(test_series_split_by_other_inputs);
    RUN_TEST(test_series_split_by_run);
    RUN_TEST(test_series_ignores_what_does_not_matter);
    RUN_TEST(test_series_uses_measured_rows);
    RUN_TEST(test_series_limit);
}
