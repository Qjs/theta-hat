#pragma once

#include "core/bootstrap.h"
#include "core/compare.h"
#include "core/fit.h"
#include "core/stats.h"
#include "q_util.h"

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

void pe_session_set_level(PeSession *s, f64 level); /* such as 0.95; changes intervals only */

/* The parameter table, in the model's order. While the model has an error these are the rows of the
 * last valid one. Values are remembered by name when a parameter leaves the model and returns. */
typedef struct {
    char name[PE_NAME_CAP];
    bool per_run;
    f64 start, lo, hi; /* start is NaN until set; no bound is an infinity */
} PeParamRow;
int pe_session_nparam(const PeSession *s);
PeParamRow *pe_session_param(PeSession *s, int i); /* call pe_session_params_changed after editing */
/* Where a fit starts parameter i: its start value, or without one the mean of the column when the
 * parameter is all of a measured equation. NaN when a start value is needed. */
f64 pe_session_start(const PeSession *s, int i);
void pe_session_params_changed(PeSession *s, bool bounds_changed);

bool pe_session_can_fit(const PeSession *s, const char **why_not);
bool pe_session_fit(PeSession *s, const PeFitOptions *o); /* false: see the view's note */
void pe_session_tick(PeSession *s, f64 budget_ms);        /* advances a running fit by at least one step */
void pe_session_cancel(PeSession *s); /* the bootstrap when one is running, or else the fit */
/* Refit many data sets drawn from this one, after a fit with sound intervals. pe_session_tick
 * advances it. False: see the view's boot_note. */
bool pe_session_bootstrap(PeSession *s, const PeBootOptions *o);

/* Give the bootstrap that has just begun to helpers. Returns the bytes for pe_job_read, which the caller
 * frees, or NULL when none is running or there is no memory. From then on pe_session_tick leaves the
 * refits to them. id must be the view's boot_id: anything for an older bootstrap is ignored. */
u8 *pe_session_boot_share(PeSession *s, size_t *len);
int pe_session_boot_claim(PeSession *s, int id, int most, int *from);
/* False only when the answer is wrong: one that comes after a cancel is no fault of the helper. */
bool pe_session_boot_put(PeSession *s, int id, int from, int n, const f64 *results, size_t len);
/* The helpers failed: pe_session_tick does the rest. */
void pe_session_boot_alone(PeSession *s);

/* What the next bootstrap will use. PE_BOOT_RESIDUAL stands for the way that suits the objective. */
void pe_session_set_boot_options(PeSession *s, const PeBootOptions *o);

/* An estimate from an earlier session, only to compare a new fit with. run is empty unless the
 * parameter differs by run. */
typedef struct {
    char name[PE_NAME_CAP], run[PE_NAME_CAP];
    f64 value, se;
} PeSavedEstimate;
/* Replace everything: the model text, the table, which is taken over and left empty, start values and
 * bounds by name, and saved estimates. False without memory: then nothing changes. */
bool pe_session_replace(PeSession *s, const char *text, PeTable *table, const PeParamRow *rows, int nrow,
                        const PeSavedEstimate *saved, int nsaved);
/* Start values and bounds remembered by name, of parameters that left the model or are still in it. The
 * rows from pe_session_param are newer. NULL past the end. */
const PeParamRow *pe_session_remembered(const PeSession *s, int i);

/* Every sound fit joins the comparison by itself. Any change to the data empties it. */
void pe_session_compare_remove(PeSession *s, int i); /* by position; a negative i removes all */

/* Read-only; valid until the next call that changes the session. Pointers are NULL when there is
 * nothing current to show. */
typedef struct {
    u32 version; /* changes whenever the model, data, parameters or intervals do */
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
    f64 sse, level;
    const f64 *params;                     /* free vector */
    const PeStats *stats;
    bool boot_running;
    int boot_done, boot_refits;     /* progress while running */
    int boot_id;                    /* another number for every bootstrap */
    const PeBootResult *boot;       /* finished, at the view's level */
    const PeBoot *boot_fits;        /* the same one, for pe_boot_limits */
    const PeDiags *boot_warnings;
    const char *boot_note;          /* why there is none; may be empty */
    const PeComparison *compared;   /* sound fits of these data, also of earlier models; never NULL */
    int compared_id;                /* the current fit's id in it, or -1 */
    const char *compared_note;      /* why the current fit is not in it; may be empty */
    PeBootOptions boot_options;     /* for the next bootstrap */
    const PeSavedEstimate *saved;   /* of the project opened, until the model, data or bounds change */
    int nsaved;
    const char *saved_note;         /* whether a new fit agrees with them, in words; may be empty */
    bool saved_differs;
} PeView;
void pe_session_view(const PeSession *s, PeView *v);

int pe_example_count(void);
const char *pe_example_title(int i);
bool pe_session_load_example(PeSession *s, int i); /* replaces everything */

/* A CSV with the columns the model needs and two example rows. Names with a start value count as
 * parameters; without data nothing else tells them from columns. Caller frees. */
char *pe_session_template_csv(const PeSession *s);

/* Tests only: make the compiled model wrong, to prove the cross-check notices. */
void pe_session_break_tape(PeSession *s);
