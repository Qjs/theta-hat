#ifndef PE_SESSION_H
#define PE_SESSION_H

#include "core/fit.h"
#include "core/stats.h"

/* Everything the application knows, without a window. Results always belong to the current model
 * and data: any change to either cancels a running fit and removes old results. */
typedef struct PeSession PeSession;

PeSession *pe_session_new(void); /* NULL without memory */
void pe_session_free(PeSession *s);

void pe_session_set_text(PeSession *s, const char *text);
const char *pe_session_text(const PeSession *s);

/* As pe_table_import. A refused import changes nothing, results included. */
bool pe_session_import(PeSession *s, const PeRawTable *files, const char *const *names, int n, const PeImportOptions *o,
                       PeDiags *d);
void pe_session_clear_table(PeSession *s);
bool pe_session_edit_cell(PeSession *s, int row, int col, const char *text);
int pe_session_add_row(PeSession *s);
bool pe_session_delete_row(PeSession *s, int row);
bool pe_session_add_column(PeSession *s, const char *name);

void pe_session_set_level(PeSession *s, double level); /* such as 0.95; changes intervals only */

/* The parameter table, in the model's order. While the model has an error these are the rows of the
 * last valid one. Values are remembered by name when a parameter leaves the model and returns. */
typedef struct {
    char name[PE_NAME_CAP];
    bool per_run;
    double start, lo, hi; /* start is NaN until set; no bound is an infinity */
} PeParamRow;
int pe_session_nparam(const PeSession *s);
PeParamRow *pe_session_param(PeSession *s, int i); /* call pe_session_params_changed after editing */
void pe_session_params_changed(PeSession *s, bool bounds_changed);

bool pe_session_can_fit(const PeSession *s, const char **why_not);
bool pe_session_fit(PeSession *s, const PeFitOptions *o); /* false: see the view's note */
void pe_session_tick(PeSession *s, double budget_ms);     /* advances a running fit by at least one step */
void pe_session_cancel(PeSession *s);

/* Read-only; valid until the next call that changes the session. Pointers are NULL when there is
 * nothing current to show. */
typedef struct {
    unsigned version; /* changes whenever the model, data, parameters or intervals do */
    const PeModel *model;
    const PeTape *tape;
    const PeTable *table;
    const PeDataset *data;
    char *const *deriv_text;                  /* model->neq x model->nparam */
    const PeDiags *errors, *hints;            /* positions in the model text */
    const PeDiags *data_errors;               /* line and col are table row and column, from 1 */
    const PeDiags *warnings;                  /* about the result */
    bool started;                             /* fit_status describes a fit */
    PeFitStatus fit_status;
    const char *note;                         /* how the last fit went, in words; may be empty */
    int iterations;
    double sse, level;
    const double *params;                     /* free vector */
    const PeStats *stats;
} PeView;
void pe_session_view(const PeSession *s, PeView *v);

int pe_example_count(void);
const char *pe_example_title(int i);
bool pe_session_load_example(PeSession *s, int i); /* replaces everything */

char *pe_session_results_csv(const PeSession *s);  /* caller frees; NULL without results */
/* A CSV with the columns the model needs and two example rows. Names with a start value count as
 * parameters; without data nothing else tells them from columns. Caller frees. */
char *pe_session_template_csv(const PeSession *s);

/* Tests only: make the compiled model wrong, to prove the cross-check notices. */
void pe_session_break_tape(PeSession *s);

#endif
