#ifndef PE_TEST_HELPERS_H
#define PE_TEST_HELPERS_H

#include "core/table.h"

/* Import CSV texts as files; fails the test when the text itself cannot be read. */
bool import_csv(PeTable *t, bool append, PeDiags *d, int n, const char *const *names, const char *const *texts);
/* One file named data.csv that must import. */
void import_one(PeTable *t, const char *csv);
#endif
