#ifndef PE_TEST_HELPERS_H
#define PE_TEST_HELPERS_H

#include "core/fit.h"
#include "core/table.h"

/* Import CSV texts as files; fails the test when the text itself cannot be read. */
bool import_csv(PeTable *t, bool append, PeDiags *d, int n, const char *const *names, const char *const *texts);
/* One file named data.csv that must import. */
void import_one(PeTable *t, const char *csv);

/* A model and its data, ready to fit. */
typedef struct {
    PeProgram prog;
    PeModel model;
    PeTape tape;
    PeTable table;
    PeDataset data;
    PeProblem p;
} Case;
void case_open(Case *c, const char *model, const char *csv);
void case_close(Case *c);
int case_index(const Case *c, const char *param, int run);
/* Fit from starts given by name: "a", 1.0, "b", 2.0, NULL. Every per-run copy gets the same start. */
PeFit *case_fit(Case *c, PeFitStatus *status, ...);

/* A NIST problem read from its original file. */
typedef struct {
    int n, np;
    double start[2][9], value[9], sd[9], sse;
    char csv[40000];
} Nist;
extern const struct NistModel { const char *name, *model; int start; } NIST[10];
void nist_read(const char *name, Nist *out);
PeFit *nist_fit(Case *c, const Nist *n, int start, PeFitStatus *status);
#endif
