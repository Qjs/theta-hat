#include "core/bind.h"
#include "core/helptext.h"
#include "suites.h"
#include "unity.h"
#include <stdio.h>
#include <string.h>

static const char *DATA = (const char *)pe_help_data_format, *LANG = (const char *)pe_help_model_language;

static bool tag_is(const PeHelpBlock *b, const char *tag) {
    return b->kind == PE_HELP_CODE && (int)strlen(tag) == b->tag_len && !strncmp(b->tag, tag, strlen(tag));
}

static bool model_parses(const char *text, size_t len, PeDiags *d) {
    PeProgram p;
    PeModel m = {0};
    pe_diag_clear(d);
    const bool ok = pe_parse(text, len, &p, d) && pe_model_build(&p, NULL, 0, &m, d, NULL);
    pe_model_free(&m);
    pe_program_free(&p);
    return ok;
}

/* Read, import and match with y = a*x + b, as the app would. */
static bool data_works(const char *text, size_t len, PeDiags *d) {
    PeRawTable raw;
    PeTable t = {0};
    PeProgram p;
    PeModel m;
    PeDataset s;
    const char *file = "f.csv", *model = "y = a*x + b", *cols[32];
    pe_diag_clear(d);
    if (!pe_csv_read(text, len, file, &(PeCsvOptions){0, false, false}, &raw, d)) return false;
    TEST_ASSERT_TRUE(pe_table_import(&t, &raw, &file, 1, &(PeImportOptions){false, false}, d));
    pe_raw_free(&raw);
    for (int i = 0; i < t.ncol; i++) cols[i] = t.names[i];
    TEST_ASSERT_TRUE(pe_parse(model, strlen(model), &p, d) && pe_model_build(&p, cols, t.ncol, &m, d, NULL));
    const bool ok = pe_bind(&m, &t, &s, d);
    if (ok) pe_dataset_free(&s);
    pe_model_free(&m);
    pe_program_free(&p);
    pe_table_free(&t);
    return ok;
}

static void test_help_examples_behave_as_stated(void) {
    int works = 0, refused = 0;
    PeHelpBlock b;
    PeDiags d;
    char msg[200];
    for (int page = 0; page < 2; page++)
        for (const char *at = page ? LANG : DATA; pe_help_next(&at, &b);) {
            if (b.kind != PE_HELP_CODE) continue;
            snprintf(msg, sizeof msg, "%.*s", b.len < 180 ? b.len : 180, b.text);
            const bool valid = tag_is(&b, "csv valid") || tag_is(&b, "model valid");
            TEST_ASSERT_TRUE_MESSAGE(valid || tag_is(&b, "csv invalid") || tag_is(&b, "model invalid"), msg);
            const bool ok = b.tag[0] == 'c' ? data_works(b.text, (size_t)b.len, &d) : model_parses(b.text, (size_t)b.len, &d);
            TEST_ASSERT_EQUAL_INT_MESSAGE(valid, ok, msg);
            if (valid) works++;
            else refused++;
        }
    TEST_ASSERT_GREATER_OR_EQUAL_INT(14, works);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(10, refused);
}

/* Does the page have this section, and does it hold valid and invalid examples? */
static bool section(const char *page, const char *anchor, bool *valid, bool *invalid) {
    PeHelpBlock b;
    bool inside = false, found = false;
    *valid = *invalid = false;
    while (pe_help_next(&page, &b)) {
        if (b.kind == PE_HELP_HEADING) {
            char a[80];
            pe_help_anchor(b.text, b.len, a, sizeof a);
            inside = !strcmp(a, anchor);
            found = found || inside;
        } else if (inside) {
            *valid = *valid || tag_is(&b, "csv valid");
            *invalid = *invalid || tag_is(&b, "csv invalid");
        }
    }
    return found;
}

static void test_help_covers_the_data_rules(void) {
    static const char *both[] = {"header-row", "one-row-per-observation", "run", "numbers", "decimal-commas", "blanks"};
    static const char *text[] = {"limits", "spreadsheets", "several-files"};
    bool valid, invalid;
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_TRUE_MESSAGE(section(DATA, both[i], &valid, &invalid), both[i]);
        TEST_ASSERT_TRUE_MESSAGE(valid && invalid, both[i]);
    }
    for (int i = 0; i < 3; i++) TEST_ASSERT_TRUE_MESSAGE(section(DATA, text[i], &valid, &invalid), text[i]);
}

static void check_topic(const PeDiags *d) {
    bool v, i;
    TEST_ASSERT_GREATER_THAN_INT(0, d->n);
    for (int k = 0; k < d->n; k++) {
        TEST_ASSERT_NOT_NULL_MESSAGE(d->items[k].help, d->items[k].msg);
        TEST_ASSERT_TRUE_MESSAGE(section(DATA, d->items[k].help, &v, &i), d->items[k].help);
    }
}

static void test_help_explains_every_refusal(void) {
    static const char *bad[] = {"", "x,y\n", "x,x\n1,2\n", "x,y\n1\n", "PK\3\4....", "\xFF\xFEx", "x,\"y\n1,2\n", "x,y\n1,abc\n",
                                "x,y\n,1\n", "x;y\n1,5;2\n", "x,y\n1,<3\n", "x,y\n1,\n", "run,x,y\n,1,2\n", "p,q\n1,2\n"};
    PeDiags d;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        TEST_ASSERT_FALSE_MESSAGE(data_works(bad[i], strlen(bad[i]), &d), bad[i]);
        check_topic(&d);
    }
}

static void test_help_lists_exactly_the_functions(void) {
    PeHelpBlock b;
    bool seen[64] = {false}, inside = false;
    for (const char *at = LANG; pe_help_next(&at, &b);) {
        if (b.kind == PE_HELP_HEADING) inside = b.len == 9 && !strncmp(b.text, "Functions", 9);
        if (!inside || b.kind != PE_HELP_BULLET) continue;
        for (int i = 0; i < b.len; i++) {
            if (b.text[i] != '(') continue;
            int a = i;
            while (a > 0 && b.text[a - 1] != ' ') a--;
            char name[32];
            snprintf(name, sizeof name, "%.*s", i - a, b.text + a);
            int f = 0;
            while (f < pe_function_count() && strcmp(name, pe_function_name(f))) f++;
            TEST_ASSERT_LESS_THAN_INT_MESSAGE(pe_function_count(), f, name);
            seen[f] = true;
        }
    }
    for (int f = 0; f < pe_function_count(); f++) TEST_ASSERT_TRUE_MESSAGE(seen[f], pe_function_name(f));
    static const char *words[] = {"fixed ", "per_run ", "objective least_squares weights ", "a^b", "a/b", "a < b", "a <= b", "a > b", "a >= b"};
    for (size_t i = 0; i < sizeof words / sizeof *words; i++) TEST_ASSERT_NOT_NULL_MESSAGE(strstr(LANG, words[i]), words[i]);
}

static void test_help_promises_nothing_missing(void) {
    static const char *later[] = {"likelihood", "lognormal", "poisson", "/dt", "ODE", "differential", "bootstrap", "time-varying", "`", "**"};
    for (size_t i = 0; i < sizeof later / sizeof *later; i++) {
        const char *in = strstr(LANG, later[i]);
        while (in && !strcmp(later[i], "`") && (in[1] == '`' || in[-1] == '`')) in = strstr(in + 1, "`");
        TEST_ASSERT_NULL_MESSAGE(in, later[i]);
        in = strstr(DATA, later[i]);
        while (in && !strcmp(later[i], "`") && (in[1] == '`' || in[-1] == '`')) in = strstr(in + 1, "`");
        TEST_ASSERT_NULL_MESSAGE(in, later[i]);
    }
}

void suite_help(void) {
    RUN_TEST(test_help_examples_behave_as_stated);
    RUN_TEST(test_help_covers_the_data_rules);
    RUN_TEST(test_help_explains_every_refusal);
    RUN_TEST(test_help_lists_exactly_the_functions);
    RUN_TEST(test_help_promises_nothing_missing);
}
