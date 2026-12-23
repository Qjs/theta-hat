#include "helpers.h"
#include "unity.h"
#include <string.h>

bool import_csv(PeTable *t, bool append, PeDiags *d, int n, const char *const *names, const char *const *texts) {
    PeRawTable raw[4];
    const PeCsvOptions o = {0, false, false};
    pe_diag_clear(d);
    for (int i = 0; i < n; i++) {
        bool ok = pe_csv_read(texts[i], strlen(texts[i]), names[i], &o, &raw[i], d);
        TEST_ASSERT_TRUE_MESSAGE(ok, d->n ? d->items[0].msg : texts[i]);
    }
    const PeImportOptions io = {append};
    bool ok = pe_table_import(t, raw, names, n, &io, d);
    for (int i = 0; i < n; i++) pe_raw_free(&raw[i]);
    return ok;
}

void import_one(PeTable *t, const char *csv) {
    PeDiags d;
    const char *name = "data.csv";
    TEST_ASSERT_TRUE_MESSAGE(import_csv(t, false, &d, 1, &name, &csv), d.n ? d.items[0].msg : csv);
}
