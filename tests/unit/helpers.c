#include "helpers.h"
#include "q_util.h"
#include "sym/sym.h"
#include "unity.h"
#include <math.h>
#include <stdarg.h>
#include <string.h>

bool import_csv(PeTable *t, bool append, PeDiags *d, int n, const char *const *names, const char *const *texts) {
    PeRawTable raw[4];
    const PeCsvOptions o = {0, false, false};
    pe_diag_clear(d);
    for (int i = 0; i < n; i++) {
        bool ok = pe_csv_read(texts[i], strlen(texts[i]), names[i], &o, &raw[i], d);
        TEST_ASSERT_TRUE_MESSAGE(ok, d->n ? d->items[0].msg : texts[i]);
    }
    const PeImportOptions io = {append, false};
    bool ok = pe_table_import(t, raw, names, n, &io, d);
    for (int i = 0; i < n; i++) pe_raw_free(&raw[i]);
    return ok;
}

void import_one(PeTable *t, const char *csv) {
    PeDiags d;
    const char *name = "data.csv";
    TEST_ASSERT_TRUE_MESSAGE(import_csv(t, false, &d, 1, &name, &csv), d.n ? d.items[0].msg : csv);
}

void case_open(Case *c, const char *model, const char *csv) {
    memset(c, 0, sizeof *c);
    PeDiags d;
    import_one(&c->table, csv);
    const char *cols[64];
    for (int i = 0; i < c->table.ncol; i++) cols[i] = c->table.names[i];
    pe_diag_clear(&d);
    bool ok = pe_parse(model, strlen(model), &c->prog, &d) &&
              pe_model_build(&c->prog, cols, c->table.ncol, &c->model, &d, NULL) &&
              pe_sym_compile(&c->model, &c->tape, NULL, &d) && pe_bind(&c->model, &c->table, &c->data, &d);
    TEST_ASSERT_TRUE_MESSAGE(ok, d.n ? d.items[0].msg : model);
    c->p = (PeProblem){&c->model, &c->tape, &c->data};
}

void case_close(Case *c) {
    pe_dataset_free(&c->data);
    pe_table_free(&c->table);
    pe_tape_free(&c->tape);
    pe_model_free(&c->model);
    pe_program_free(&c->prog);
}

int case_index(const Case *c, const char *param, int run) {
    const PeSymbol *s = pe_model_find(&c->model, param);
    TEST_ASSERT_NOT_NULL_MESSAGE(s, param);
    return pe_problem_free_index(&c->p, s->slot, run);
}

PeFit *case_fit(Case *c, PeFitStatus *status, ...) {
    f64 start[64];
    for (int i = 0; i < 64; i++) start[i] = NAN;
    va_list args;
    va_start(args, status);
    for (const char *name; (name = va_arg(args, const char *)) != NULL;) {
        const f64 v = va_arg(args, f64);
        for (int r = 0; r < c->data.nrun; r++) start[case_index(c, name, r)] = v;
    }
    va_end(args);
    PeDiags d;
    pe_diag_clear(&d);
    PeFit *f = pe_fit_begin(&c->p, start, NULL, NULL, NULL, &d);
    TEST_ASSERT_NOT_NULL_MESSAGE(f, d.n ? d.items[0].msg : "");
    *status = pe_fit_step(f, 1000000);
    return f;
}
