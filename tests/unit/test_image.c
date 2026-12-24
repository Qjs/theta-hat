#include "plot/image.h"
#include "q_util.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 800, H = 500 };

static u8 *image(const PeView *v, PeChart c, bool dark) {
    PeDiags d;
    pe_diag_clear(&d);
    u8 *px = pe_image_chart(v, &c, "A caption", false, W, H, dark, &d);
    TEST_ASSERT_NOT_NULL_MESSAGE(px, d.n ? d.items[0].msg : "no message");
    TEST_ASSERT_EQUAL_INT(0, d.total);
    return px;
}
static bool is_series(const u8 *p) { return p[0] == 0x25 && p[1] == 0x7D && p[2] == 0xE0; } /* the first, light */
static int count_series(const u8 *px) {
    int n = 0;
    for (int i = 0; i < W * H; i++) n += is_series(px + 4 * i);
    return n;
}

static void test_image_of_every_example_and_kind(void) {
    PeSession *s = pe_session_new();
    for (int i = 0; i < pe_example_count(); i++) {
        TEST_ASSERT_TRUE(pe_session_load_example(s, i));
        TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
        PeView v;
        while (pe_session_view(s, &v), v.fit_status == PE_FIT_RUNNING) pe_session_tick(s, 100);
        int eq = 0;
        while (!pe_equation_measured(v.model, eq)) eq++;
        for (int kind = PE_CHART_FIT; kind <= PE_CHART_SENSITIVITY; kind++) {
            if (!v.model->ninput && kind != PE_CHART_RESIDUALS) continue; /* no axis to draw it against */
            u8 *px = image(&v, (PeChart){(PeChartKind)kind, eq, v.model->ninput ? 0 : -1, 0, true, true, false}, false);
            TEST_ASSERT_GREATER_THAN_INT_MESSAGE(100, count_series(px), pe_example_title(i));
            for (int k = 0; k < W * H; k++) TEST_ASSERT_EQUAL_INT(255, px[4 * k + 3]);
            free(px);
        }
    }
    pe_session_free(s);
}

/* Bands from a bootstrap are worked out bit by bit and then drawn in place of those of the fit. */
static void test_image_with_bootstrap_bands(void) {
    PeSession *s = pe_session_new();
    TEST_ASSERT_TRUE(pe_session_load_example(s, 0));
    TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
    PeView v;
    while (pe_session_view(s, &v), v.fit_status == PE_FIT_RUNNING) pe_session_tick(s, 100);
    PeChart c = {.kind = PE_CHART_FIT, .ci = true, .pi = true, .boot = true};
    u8 *before = image(&v, c, false);
    TEST_ASSERT_FALSE(pe_chart_prepare(&v, &c).boot); /* there is none yet */
    TEST_ASSERT_TRUE(pe_session_bootstrap(s, &(PeBootOptions){PE_BOOT_RESIDUAL, 500, 1}));
    while (pe_session_view(s, &v), v.boot_running) pe_session_tick(s, 100);
    PeChartInfo info = pe_chart_prepare(&v, &c);
    TEST_ASSERT_TRUE(info.ok && info.boot && info.bands_done == 0);
    TEST_ASSERT_FALSE(pe_chart_bands(&v, &c, 0));
    info = pe_chart_prepare(&v, &c);
    TEST_ASSERT_TRUE(info.bands_done > 0 && info.bands_done < 1);
    int calls = 0;
    while (!pe_chart_bands(&v, &c, 0)) calls++;
    TEST_ASSERT_GREATER_THAN_INT(100, calls);
    info = pe_chart_prepare(&v, &c);
    TEST_ASSERT_TRUE(info.bands_done == 1 && info.gaps == 0);
    char why[200];
    pe_chart_gaps(&v, &c, why, sizeof why);
    TEST_ASSERT_EQUAL_STRING("", why);
    u8 *after = image(&v, c, false), *again = image(&v, c, false);
    TEST_ASSERT_TRUE(memcmp(before, after, W * H * 4) != 0);
    TEST_ASSERT_EQUAL_MEMORY(after, again, W * H * 4);
    c.boot = false;
    u8 *fit = image(&v, c, false);
    TEST_ASSERT_EQUAL_MEMORY(before, fit, W * H * 4);
    int tinted = 0, both = 0; /* the bands themselves are there, and much the same */
    for (int i = 0; i < W * H; i++) {
        const bool a = before[4 * i + 2] > before[4 * i] + 10, b = after[4 * i + 2] > after[4 * i] + 10;
        tinted += a;
        both += a && b;
    }
    TEST_ASSERT_GREATER_THAN_INT(W * H / 20, both);
    TEST_ASSERT_GREATER_THAN_INT(tinted * 7 / 10, both);
    free(before);
    free(after);
    free(again);
    free(fit);
    pe_session_free(s);
}

/* Points on a line must land on a line, evenly spaced: find each marker by its colour. */
static void test_image_puts_points_where_they_belong(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a*x");
    PeRawTable raw;
    PeDiags d;
    pe_diag_clear(&d);
    const char *csv = "x,y\n1,10\n2,20\n3,30\n4,40\n5,50\n", *name = "d.csv";
    TEST_ASSERT_TRUE(pe_csv_read(csv, strlen(csv), name, &(PeCsvOptions){0, false, false}, &raw, &d));
    TEST_ASSERT_TRUE(pe_session_import(s, &raw, &name, 1, &(PeImportOptions){false, false}, &d));
    pe_raw_free(&raw);
    PeView v;
    pe_session_view(s, &v);
    u8 *px = image(&v, (PeChart){.kind = PE_CHART_FIT}, false);
    f64 cx[8] = {0}, cy[8] = {0};
    int count[8] = {0}, n = 0, empty = 9;
    for (int x = 0; x < W; x++) {
        int here = 0;
        for (int y = 0; y < H; y++) {
            if (!is_series(px + (y * W + x) * 4)) continue;
            if (!here++ && empty > 8) {
                TEST_ASSERT_LESS_THAN_INT(8, n);
                n++;
            }
            cx[n - 1] += x;
            cy[n - 1] += y;
            count[n - 1]++;
            empty = 0;
        }
        if (!here) empty++;
    }
    TEST_ASSERT_EQUAL_INT(5, n);
    for (int i = 0; i < 5; i++) {
        TEST_ASSERT_GREATER_THAN_INT(20, count[i]);
        cx[i] /= count[i];
        cy[i] /= count[i];
    }
    TEST_ASSERT_GREATER_THAN_INT(500, (int)(cx[4] - cx[0])); /* the axes fit the data */
    TEST_ASSERT_GREATER_THAN_INT(250, (int)(cy[0] - cy[4]));
    for (int i = 1; i < 4; i++) {
        TEST_ASSERT_DOUBLE_WITHIN(1, cx[0] + (cx[4] - cx[0]) * i / 4, cx[i]);
        TEST_ASSERT_DOUBLE_WITHIN(1, cy[0] + (cy[4] - cy[0]) * i / 4, cy[i]);
    }
    free(px);
    pe_session_free(s);
}

/* Thousands of points must not hide the curve through them, nor the curve them. */
static void test_image_shows_the_curve_among_many_points(void) {
    PeSession *s = pe_session_new();
    pe_session_set_text(s, "y = a*x + b");
    enum { N = 5000 };
    char *csv = malloc(N * 32 + 8);
    size_t len = (size_t)sprintf(csv, "x,y\n");
    for (int i = 0; i < N; i++) len += (size_t)sprintf(csv + len, "%d,%g\n", i, 2 * i + 3000 * sin(i * 12.9898));
    PeRawTable raw;
    PeDiags d;
    pe_diag_clear(&d);
    const char *name = "d.csv";
    TEST_ASSERT_TRUE(pe_csv_read(csv, len, name, &(PeCsvOptions){0, false, false}, &raw, &d));
    free(csv);
    TEST_ASSERT_TRUE(pe_session_import(s, &raw, &name, 1, &(PeImportOptions){false, false}, &d));
    pe_raw_free(&raw);
    pe_session_param(s, 0)->start = 1;
    pe_session_param(s, 1)->start = 0;
    pe_session_params_changed(s, false);
    TEST_ASSERT_TRUE(pe_session_fit(s, NULL));
    PeView v;
    while (pe_session_view(s, &v), v.fit_status == PE_FIT_RUNNING) pe_session_tick(s, 100);
    u8 *px = image(&v, (PeChart){.kind = PE_CHART_FIT, .ci = true, .pi = true}, false);
    int thin = 0, tinted = 0;
    for (int x = 0; x < W; x++) {
        int full = 0, top = H, bottom = 0;
        for (int y = 0; y < H; y++) {
            const u8 *p = px + (y * W + x) * 4;
            if (is_series(p)) {
                full++;
                if (y < top) top = y;
                bottom = y;
            }
            tinted += p[2] > p[0] + 10;
        }
        thin += full > 0 && bottom - top < 5; /* the full colour is found only on the line */
    }
    TEST_ASSERT_GREATER_THAN_INT(650, thin);
    TEST_ASSERT_GREATER_THAN_INT(W * H / 10, tinted);
    free(px);
    pe_session_free(s);
}

static void test_image_repeats_and_changes(void) {
    PeSession *s = pe_session_new(), *other = pe_session_new();
    TEST_ASSERT_TRUE(pe_session_load_example(s, 0));
    TEST_ASSERT_TRUE(pe_session_load_example(other, 1));
    PeView v, w;
    pe_session_view(s, &v);
    pe_session_view(other, &w);
    const PeChart c = {.kind = PE_CHART_FIT, .eq = v.model->neq - 1};
    u8 *a = image(&v, c, false), *b = image(&w, (PeChart){.eq = w.model->neq - 1}, false), *again = image(&v, c, false),
                  *dark = image(&v, c, true);
    TEST_ASSERT_EQUAL_MEMORY(a, again, W * H * 4); /* another session in between leaves nothing behind */
    TEST_ASSERT_TRUE(memcmp(a, b, W * H * 4) != 0);
    TEST_ASSERT_TRUE(a[0] > 200 && dark[0] < 60);
    free(a);
    free(b);
    free(again);
    free(dark);
    pe_session_free(s);
    pe_session_free(other);
}

static void test_image_refuses_what_it_cannot_draw(void) {
    PeSession *s = pe_session_new();
    pe_session_load_example(s, 0);
    PeView v;
    pe_session_view(s, &v);
    const struct { PeChart c; int w, h; } bad[] = {{{0}, 199, 500}, {{0}, 800, 2001}, {{.eq = 99}, 800, 500}, {{.input = 99}, 800, 500},
                                                   {{.input = -1}, 800, 500}, {{.kind = PE_CHART_RESIDUALS}, 800, 500},
                                                   {{.kind = PE_CHART_SENSITIVITY}, 800, 500}, {{.kind = PE_CHART_EQUATION}, 800, 500}};
    for (int i = 0; i < 8; i++) { /* the last three need a fit */
        PeDiags d;
        pe_diag_clear(&d);
        TEST_ASSERT_NULL(pe_image_chart(&v, &bad[i].c, NULL, false, bad[i].w, bad[i].h, false, &d));
        TEST_ASSERT_EQUAL_INT(1, d.total);
    }
    pe_session_set_text(s, "y = ");
    pe_session_view(s, &v);
    PeDiags d;
    pe_diag_clear(&d);
    TEST_ASSERT_NULL(pe_image_chart(&v, &(PeChart){0}, NULL, false, W, H, false, &d));
    TEST_ASSERT_EQUAL_INT(1, d.total);
    pe_session_free(s);
}

void suite_image(void) {
    RUN_TEST(test_image_of_every_example_and_kind);
    RUN_TEST(test_image_with_bootstrap_bands);
    RUN_TEST(test_image_puts_points_where_they_belong);
    RUN_TEST(test_image_shows_the_curve_among_many_points);
    RUN_TEST(test_image_repeats_and_changes);
    RUN_TEST(test_image_refuses_what_it_cannot_draw);
}
