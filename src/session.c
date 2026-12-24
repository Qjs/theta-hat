#include "session.h"
#include "core/job.h"
#include "core/likelihood.h"
#include "examples.h"
#include "q_util.h"
#include "sym/sym.h"
#include "text.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct PeSession {
    char *text;
    PeProgram prog;
    PeModel model;
    PeTape tape;
    char **deriv;
    bool compiled; /* model, tape and deriv are valid */
    PeTable table;
    PeDataset data;
    bool bound; /* data belongs to this model and table */
    PeDiags errors, hints, data_errors, warnings;

    PeParamRow rows[PE_MAX_PARAMS];
    int nrow;
    PeParamRow *kept; /* values of every name that ever had one */
    int nkept, cap_kept;

    PeFit *fit; /* only while running */
    bool started;
    PeFitStatus status;
    int iterations;
    f64 sse, level;
    u32 version;
    f64 *params, *lo, *hi; /* one block of 3 x nfree, NULL without a result */
    PeStats stats;
    bool has_stats;
    char note[320], why[160];

    PeBoot *boot; /* running, or finished when boot_done */
    bool boot_done, boot_shared; /* shared: helpers do the refits */
    int boot_id;
    PeDiags boot_warnings;
    char boot_note[320];

    PeComparison compared;
    int compared_id;
    char compared_note[320];

    PeBootOptions boot_options;
    PeSavedEstimate *saved;
    int nsaved;
    char saved_note[400];
    bool saved_differs;
};

static void compare_saved(PeSession *s);

/* ---- parameters by name ------------------------------------------------------- */

static PeParamRow *find_kept(PeSession *s, const char *name) {
    for (int i = 0; i < s->nkept; i++)
        if (!strcmp(s->kept[i].name, name)) return &s->kept[i];
    return NULL;
}

static bool is_set(const PeParamRow *r) { return !isnan(r->start) || isfinite(r->lo) || isfinite(r->hi); }

static void keep_rows(PeSession *s) {
    for (int i = 0; i < s->nrow; i++) {
        const PeParamRow *r = &s->rows[i];
        PeParamRow *k = find_kept(s, r->name);
        if (!k && !is_set(r)) continue;
        if (!k) {
            if (s->nkept == s->cap_kept) {
                const int cap = s->cap_kept ? s->cap_kept * 2 : 32;
                PeParamRow *bigger = realloc(s->kept, (size_t)cap * sizeof *bigger);
                if (!bigger) return; /* values are still in the rows on screen */
                s->kept = bigger;
                s->cap_kept = cap;
            }
            k = &s->kept[s->nkept++];
        }
        *k = *r;
    }
}

static void make_rows(PeSession *s) {
    keep_rows(s);
    s->nrow = s->model.nparam;
    for (int i = 0; i < s->nrow; i++) {
        const PeSymbol *y = &s->model.sym[s->model.param_sym[i]];
        PeParamRow *r = &s->rows[i];
        const PeParamRow *k = find_kept(s, y->name);
        if (k) *r = *k;
        else *r = (PeParamRow){.start = NAN, .lo = -INFINITY, .hi = INFINITY};
        strcpy(r->name, y->name);
        r->per_run = y->role == PE_PARAM_RUN;
    }
}

/* ---- keeping everything in step ------------------------------------------------- */

static PeProblem problem(const PeSession *s) { return (PeProblem){&s->model, &s->tape, &s->data}; }

static void drop_boot(PeSession *s) {
    pe_boot_free(s->boot);
    s->boot = NULL;
    s->boot_done = s->boot_shared = false;
    s->boot_note[0] = 0;
    pe_diag_clear(&s->boot_warnings);
}

static void drop_result(PeSession *s) {
    s->version++;
    drop_boot(s);
    free(s->params);
    s->params = s->lo = s->hi = NULL;
    if (s->has_stats) pe_stats_free(&s->stats);
    s->has_stats = false;
    s->compared_id = -1; /* the comparison itself stays: its fits are of earlier models */
    s->compared_note[0] = 0;
    pe_diag_clear(&s->warnings);
    s->note[0] = 0;
}

static void forget_comparison(PeSession *s) {
    pe_compare_clear(&s->compared);
    s->compared_id = -1;
    s->compared_note[0] = 0;
}

static void forget_saved(PeSession *s) {
    free(s->saved);
    s->saved = NULL;
    s->nsaved = 0;
    s->saved_note[0] = 0;
    s->saved_differs = false;
}

/* The model, data or bounds changed: nothing computed before still holds. */
static void invalidate(PeSession *s) {
    drop_result(s);
    forget_saved(s);
    if (s->fit) {
        pe_fit_free(s->fit);
        s->fit = NULL;
        s->status = PE_FIT_CANCELLED;
        snprintf(s->note, sizeof s->note, "The fit was cancelled because something it depends on changed.");
    } else {
        s->started = false;
    }
}

/* The mean is not kept in the row, because y = a may be the beginning of y = a*x. */
f64 pe_session_start(const PeSession *s, int slot) {
    const PeParamRow *r = &s->rows[slot];
    if (isfinite(r->start)) return r->start;
    for (int e = 0; e < s->model.neq && s->bound; e++) {
        const PeSymbol *y = &s->model.sym[s->model.eq_sym[e]];
        const PeNode *node = &s->prog.nodes[y->node];
        if (!y->is_output || node->op != PE_NAME || s->model.by_name[node->name] != s->model.param_sym[slot]) continue;
        f64 mean = 0;
        int n = 0;
        for (int i = 0; i < s->data.nobs; i++)
            if (s->data.obs_eq[i] == e) mean += (s->data.obs_y[i] - mean) / ++n;
        if (n && isfinite(mean)) return CLAMP(mean, r->lo, r->hi);
    }
    return r->start;
}

static void check_ready(PeSession *s) {
    s->why[0] = 0;
    if (!s->compiled) {
        const char *t = s->text ? s->text : "";
        while (*t == ' ' || *t == '\t' || *t == '\n' || *t == '\r') t++;
        snprintf(s->why, sizeof s->why, "%s", *t ? "Correct the model first." : "Write a model first.");
        return;
    }
    if (!s->table.nrow) {
        snprintf(s->why, sizeof s->why, "Load some data first.");
        return;
    }
    if (!s->bound) {
        snprintf(s->why, sizeof s->why, "Correct the data first.");
        return;
    }
    for (int i = 0; i < s->nrow; i++)
        if (!isfinite(pe_session_start(s, i))) {
            snprintf(s->why, sizeof s->why, "Set a start value for %s.", s->rows[i].name);
            return;
        }
}

static void rebind(PeSession *s) {
    s->version++;
    pe_dataset_free(&s->data);
    pe_diag_clear(&s->data_errors);
    s->bound = s->compiled && s->table.nrow && pe_bind(&s->model, &s->table, &s->data, &s->data_errors);
    check_ready(s);
}

static void unload_model(PeSession *s) {
    if (s->deriv) pe_sym_free_text(s->deriv, s->model.neq * s->model.nparam);
    s->deriv = NULL;
    pe_dataset_free(&s->data);
    pe_tape_free(&s->tape);
    pe_model_free(&s->model);
    pe_program_free(&s->prog);
    memset(&s->tape, 0, sizeof s->tape);
    memset(&s->prog, 0, sizeof s->prog);
    s->compiled = s->bound = false;
}

static void rebuild(PeSession *s) {
    invalidate(s);
    unload_model(s);
    pe_diag_clear(&s->errors);
    pe_diag_clear(&s->hints);
    const char *cols[PE_MAX_COLUMNS];
    for (int i = 0; i < s->table.ncol; i++) cols[i] = s->table.names[i];
    const char *text = s->text ? s->text : "";
    s->compiled = pe_parse(text, strlen(text), &s->prog, &s->errors) &&
                  pe_model_build(&s->prog, cols, s->table.ncol, &s->model, &s->errors, &s->hints) &&
                  pe_sym_compile(&s->model, &s->tape, &s->deriv, &s->errors);
    if (s->compiled) make_rows(s);
    rebind(s);
}

PeSession *pe_session_new(void) {
    PeSession *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->level = 0.95;
    s->boot_options = (PeBootOptions){PE_BOOT_RESIDUAL, PE_BOOT_DEFAULT, 1};
    rebuild(s);
    return s;
}

void pe_session_free(PeSession *s) {
    if (!s) return;
    invalidate(s);
    forget_comparison(s);
    unload_model(s);
    pe_table_free(&s->table);
    free(s->kept);
    free(s->text);
    free(s);
}

void pe_session_set_text(PeSession *s, const char *text) {
    if (s->text && !strcmp(s->text, text)) return;
    char *copy = malloc(strlen(text) + 1);
    if (!copy) {
        pe_diag_add(&s->errors, 0, 0, 0, "There is not enough memory for this model.");
        return;
    }
    strcpy(copy, text);
    free(s->text);
    s->text = copy;
    rebuild(s);
}

const char *pe_session_text(const PeSession *s) { return s->text ? s->text : ""; }

/* ---- data ------------------------------------------------------------------------- */

bool pe_session_import(PeSession *s, const PeRawTable *files, const char *const *names, int n, const PeImportOptions *o,
                       PeDiags *d) {
    if (!pe_table_import(&s->table, files, names, n, o, d)) return false;
    forget_comparison(s);
    rebuild(s);
    return true;
}

void pe_session_clear_table(PeSession *s) {
    pe_table_free(&s->table);
    forget_comparison(s);
    rebuild(s);
}

bool pe_session_edit_cell(PeSession *s, int row, int col, const char *text) {
    if (row < 0 || row >= s->table.nrow || col < 0 || col >= s->table.ncol) return false;
    if (!strcmp(pe_table_text(&s->table, row, col), text)) return true;
    if (!pe_table_set_cell(&s->table, row, col, text)) return false;
    invalidate(s);
    forget_comparison(s);
    rebind(s);
    return true;
}

int pe_session_add_row(PeSession *s) {
    const int row = pe_table_add_row(&s->table);
    if (row < 0) return -1;
    invalidate(s);
    forget_comparison(s);
    rebind(s);
    return row;
}

bool pe_session_delete_row(PeSession *s, int row) {
    if (!pe_table_delete_row(&s->table, row)) return false;
    invalidate(s);
    forget_comparison(s);
    rebind(s);
    return true;
}

bool pe_session_add_column(PeSession *s, const char *name) {
    if (!pe_table_add_column(&s->table, name)) return false;
    forget_comparison(s);
    rebuild(s);
    return true;
}

/* ---- parameters --------------------------------------------------------------------- */

int pe_session_nparam(const PeSession *s) { return s->nrow; }
PeParamRow *pe_session_param(PeSession *s, int i) { return i >= 0 && i < s->nrow ? &s->rows[i] : NULL; }

void pe_session_params_changed(PeSession *s, bool bounds_changed) {
    if (bounds_changed) invalidate(s);
    check_ready(s);
}

/* ---- fitting -------------------------------------------------------------------------- */

static void build_stats(PeSession *s) {
    const PeProblem p = problem(s);
    if (s->has_stats) pe_stats_free(&s->stats);
    pe_diag_clear(&s->warnings);
    s->has_stats = pe_stats_build(&p, s->params, s->lo, s->hi, s->sse, s->level, &s->stats, &s->warnings);
}

static void finish_boot(PeSession *s) {
    pe_diag_clear(&s->boot_warnings);
    s->version++;
    s->boot_done = pe_boot_summarise(s->boot, s->level, &s->boot_warnings);
    if (s->boot_done) return;
    char why[sizeof s->boot_note];
    snprintf(why, sizeof why, "%s", s->boot_warnings.items[s->boot_warnings.n - 1].msg);
    drop_boot(s);
    strcpy(s->boot_note, why);
}

void pe_session_set_level(PeSession *s, f64 level) {
    if (!(level > 0 && level < 1) || level == s->level) return;
    s->level = level;
    s->version++;
    if (s->has_stats) build_stats(s);
    if (s->boot_done) finish_boot(s);
}

bool pe_session_can_fit(const PeSession *s, const char **why_not) {
    if (why_not) *why_not = s->fit ? "A fit is running." : s->why;
    return !s->fit && !s->why[0];
}

static const char *operation_name(PeOp op) {
    switch (op) {
    case PE_DIV: return "division";
    case PE_POW: return "power";
    case PE_LOG:
    case PE_LOG10: return "logarithm";
    case PE_SQRT: return "square root";
    default: return "calculation";
    }
}

/* Compare the compiled model with the user's own expressions at every row. */
static bool crosscheck(PeSession *s, const f64 *values) {
    const PeProblem p = problem(s);
    f64 in[PE_MAX_INPUTS + PE_MAX_PARAMS];
    const int ni = s->model.ninput;
    int index[PE_MAX_PARAMS], last_run = -1;
    for (int r = 0; r < s->data.nrow; r++) {
        memcpy(in, s->data.in + r * ni, (size_t)ni * sizeof *in);
        if (s->data.row_run[r] != last_run) {
            last_run = s->data.row_run[r];
            for (int k = 0; k < s->model.nparam; k++) index[k] = pe_problem_free_index(&p, k, last_run);
        }
        for (int k = 0; k < s->model.nparam; k++) in[ni + k] = values[index[k]];
        int eq = 0, node = -1;
        if (pe_sym_crosscheck(&s->model, &s->tape, in, &eq, &node)) continue;
        char where[80];
        pe_table_where(&s->table, r, where, sizeof where);
        if (node >= 0)
            snprintf(s->note, sizeof s->note,
                     "%s has no value at %s: the %s on model line %d is undefined or too large there. Change the equation or "
                     "leave the row out.",
                     s->model.sym[s->model.eq_sym[eq]].name, where, operation_name(s->model.prog->nodes[node].op),
                     s->model.prog->nodes[node].line);
        else
            snprintf(s->note, sizeof s->note,
                 "Internal check failed: the simplified form of %s disagrees with your equation at %s. No result is shown.",
                 s->model.sym[s->model.eq_sym[eq]].name, where);
        return false;
    }
    return true;
}

bool pe_session_fit(PeSession *s, const PeFitOptions *o) {
    if (!pe_session_can_fit(s, NULL)) return false;
    drop_result(s);
    s->started = false;
    const PeProblem p = problem(s);
    const int n = pe_problem_nfree(&p);
    f64 *v = malloc((size_t)(3 * n + 1) * sizeof *v);
    if (!v) {
        snprintf(s->note, sizeof s->note, "There is not enough memory for this fit.");
        return false;
    }
    for (int i = 0; i < n; i++) {
        const int slot = pe_problem_slot(&p, i, NULL);
        const PeParamRow *r = &s->rows[slot];
        v[i] = pe_session_start(s, slot);
        v[n + i] = r->lo;
        v[2 * n + i] = r->hi;
    }
    PeDiags d;
    pe_diag_clear(&d);
    for (int i = 0; i < s->data.nobs && s->model.by_column; i++) s->data.obs_w[i] = 1; /* an earlier fit left its own */
    s->fit = pe_fit_begin(&p, v, v + n, v + 2 * n, o, &d);
    if (!s->fit) snprintf(s->note, sizeof s->note, "%s", d.items[0].msg);
    if (s->fit && !crosscheck(s, v)) {
        pe_fit_free(s->fit);
        s->fit = NULL;
    }
    free(v);
    if (!s->fit) return false;
    s->started = true;
    s->status = PE_FIT_RUNNING;
    s->iterations = 0;
    s->sse = NAN;
    return true;
}

static void take_result(PeSession *s) {
    const PeProblem p = problem(s);
    const int n = pe_problem_nfree(&p);
    const int bad = pe_fit_bad_obs(s->fit), steps = s->iterations;
    if (s->status == PE_FIT_DOMAIN) {
        char where[80] = "one row";
        if (bad >= 0) pe_table_where(&s->table, s->data.obs_row[bad], where, sizeof where);
        const char *name = bad >= 0 ? s->model.sym[s->model.eq_sym[s->data.obs_eq[bad]]].name : "the model";
        const PeObjective o = s->model.objective;
        if (pe_objective_relative(o))
            snprintf(s->note, sizeof s->note,
                     "With these start values, %s is not above 0 at %s, or its slope has no finite value there. The %s objective needs "
                     "predictions above 0. Change the start values, then fit again.",
                     name, where, pe_objective_name(o));
        else
            snprintf(s->note, sizeof s->note,
                     "With these start values, %s or its slope has no finite value at %s. Change the start values, then fit again.",
                     name, where);
    } else if (s->status == PE_FIT_NO_SCATTER) {
        snprintf(s->note, sizeof s->note,
                 "The curve passes through every value of %s, so its scatter cannot be estimated. Use least_squares without weights by_column.",
                 pe_equation_name(&s->model, s->data.obs_eq[bad]));
    } else {
        s->version++;
        s->params = malloc((size_t)n * 3 * sizeof *s->params);
        if (s->params) {
            s->lo = s->params + n;
            s->hi = s->lo + n;
            memcpy(s->params, pe_fit_params(s->fit), (size_t)n * sizeof *s->params);
            for (int i = 0; i < n; i++) {
                const PeParamRow *r = &s->rows[pe_problem_slot(&p, i, NULL)];
                s->lo[i] = r->lo;
                s->hi[i] = r->hi;
            }
        }
    }
    if (s->model.by_column && s->params) pe_fit_weights(s->fit, s->data.obs_w);
    pe_fit_free(s->fit);
    s->fit = NULL;
    if (s->status == PE_FIT_DOMAIN || s->status == PE_FIT_NO_SCATTER) return;
    if (!s->params) {
        snprintf(s->note, sizeof s->note, "There is not enough memory to keep the result.");
        return;
    }
    if (!crosscheck(s, s->params)) {
        free(s->params);
        s->params = s->lo = s->hi = NULL;
        return;
    }
    if (s->status == PE_FIT_CONVERGED)
        snprintf(s->note, sizeof s->note, "Converged after %d step%s.", steps, steps == 1 ? "" : "s");
    else if (s->status == PE_FIT_RANK_DEFICIENT)
        snprintf(s->note, sizeof s->note, "The fit stopped after %d step%s without determining every parameter.", steps,
                 steps == 1 ? "" : "s");
    else if (s->status == PE_FIT_MAX_ITER)
        snprintf(s->note, sizeof s->note,
                 "Stopped after %d steps without settling. The values shown are only the best so far. Try other start values.", steps);
    else
        snprintf(s->note, sizeof s->note,
                 "Stopped after %d steps: no step improved the fit, yet it has not settled. Do not rely on these values. Try other "
                 "start values.",
                 steps);
    if (s->status == PE_FIT_CONVERGED || s->status == PE_FIT_RANK_DEFICIENT) build_stats(s);
    else pe_stats_doubt(&p, s->params, s->sse, s->level, &s->warnings);
    if (s->has_stats)
        s->compared_id = pe_compare_add(&s->compared, pe_session_text(s), &p, s->params, &s->stats, s->compared_note, sizeof s->compared_note);
    compare_saved(s);
}

void pe_session_set_boot_options(PeSession *s, const PeBootOptions *o) {
    s->boot_options = *o;
    if (o->method == PE_BOOT_FITTED) s->boot_options.method = PE_BOOT_RESIDUAL;
    if (!o->refits) s->boot_options.refits = PE_BOOT_DEFAULT;
}

bool pe_session_bootstrap(PeSession *s, const PeBootOptions *o) {
    if (s->boot) s->version++; /* the old one goes */
    drop_boot(s);
    if (!s->params) {
        snprintf(s->boot_note, sizeof s->boot_note, "%s", s->fit ? "Wait for the fit." : "Fit the model first.");
        return false;
    }
    const PeProblem p = problem(s);
    PeDiags d;
    pe_diag_clear(&d);
    s->boot = pe_boot_begin(&p, s->params, s->lo, s->hi, s->has_stats ? &s->stats : NULL, o, &d);
    if (!s->boot) snprintf(s->boot_note, sizeof s->boot_note, "%s", d.items[0].msg);
    s->boot_id++;
    return s->boot != NULL;
}

static bool out_of_time(clock_t begin, f64 budget_ms) { return (f64)(clock() - begin) * 1000 / CLOCKS_PER_SEC >= budget_ms; }

void pe_session_tick(PeSession *s, f64 budget_ms) {
    const clock_t begin = clock();
    if (s->boot && !s->boot_done) {
        if (s->boot_shared) return;
        bool ended;
        do {
            ended = pe_boot_step(s->boot, 1);
        } while (!ended && !out_of_time(begin, budget_ms));
        if (ended) finish_boot(s);
        return;
    }
    if (!s->fit) return;
    do {
        s->status = pe_fit_step(s->fit, 1);
    } while (s->status == PE_FIT_RUNNING && !out_of_time(begin, budget_ms));
    s->iterations = pe_fit_iterations(s->fit);
    s->sse = pe_fit_sse(s->fit);
    if (s->status != PE_FIT_RUNNING) take_result(s);
}

void pe_session_cancel(PeSession *s) {
    if (s->boot && !s->boot_done) {
        drop_boot(s);
        snprintf(s->boot_note, sizeof s->boot_note, "Cancelled.");
        return;
    }
    if (!s->fit) return;
    pe_fit_free(s->fit);
    s->fit = NULL;
    s->status = PE_FIT_CANCELLED;
    snprintf(s->note, sizeof s->note, "Cancelled.");
}

void pe_session_compare_remove(PeSession *s, int i) {
    if (i >= s->compared.n) return;
    s->version++;
    if (i < 0) {
        forget_comparison(s);
        return;
    }
    if (s->compared.fit[i].id == s->compared_id) s->compared_id = -1;
    pe_compare_remove(&s->compared, i);
}

void pe_session_view(const PeSession *s, PeView *v) {
    memset(v, 0, sizeof *v);
    v->compared = &s->compared;
    v->compared_id = s->compared_id;
    v->compared_note = s->compared_note;
    v->version = s->version;
    v->model = s->compiled ? &s->model : NULL;
    v->tape = s->compiled ? &s->tape : NULL;
    v->deriv_text = s->compiled ? s->deriv : NULL;
    v->table = &s->table;
    v->data = s->bound ? &s->data : NULL;
    v->errors = &s->errors;
    v->hints = &s->hints;
    v->data_errors = &s->data_errors;
    v->warnings = &s->warnings;
    v->started = s->started;
    v->fit_status = s->status;
    v->note = s->note;
    v->iterations = s->iterations;
    v->sse = s->sse;
    v->level = s->level;
    v->params = s->params;
    v->stats = s->has_stats ? &s->stats : NULL;
    const PeBootResult *b = s->boot ? pe_boot_result(s->boot) : NULL;
    v->boot_running = b && !s->boot_done;
    v->boot_done = b ? b->done : 0;
    v->boot_refits = b ? b->refits : 0;
    v->boot_id = s->boot_id;
    v->boot = s->boot_done ? b : NULL;
    v->boot_fits = s->boot_done ? s->boot : NULL;
    v->boot_warnings = &s->boot_warnings;
    v->boot_note = s->boot_note;
    v->boot_options = s->boot_options;
    v->saved = s->saved;
    v->nsaved = s->nsaved;
    v->saved_note = s->saved_note;
    v->saved_differs = s->saved_differs;
}

void pe_session_break_tape(PeSession *s) {
    if (s->tape.nout) s->tape.out[0] = s->tape.out[0] ? s->tape.out[0] - 1 : 1;
}

u8 *pe_session_boot_share(PeSession *s, size_t *len) {
    if (!s->boot || s->boot_done) return NULL;
    const PeProblem p = problem(s);
    const PeBootResult *r = pe_boot_result(s->boot);
    u8 *bytes = pe_job_write(&p, s->params, s->lo, s->hi, &s->stats, &(PeBootOptions){r->method, r->refits, r->seed}, len);
    s->boot_shared = bytes != NULL;
    return bytes;
}

static bool shared(const PeSession *s, int id) { return s->boot && !s->boot_done && s->boot_shared && id == s->boot_id; }

int pe_session_boot_claim(PeSession *s, int id, int most, int *from) { return shared(s, id) ? pe_boot_claim(s->boot, most, from) : 0; }

bool pe_session_boot_put(PeSession *s, int id, int from, int n, const f64 *results, size_t len) {
    if (!shared(s, id)) return true;
    if (!pe_boot_put(s->boot, from, n, results, len)) return false;
    if (pe_boot_step(s->boot, 0)) finish_boot(s);
    return true;
}

void pe_session_boot_alone(PeSession *s) {
    if (s->boot && !s->boot_done && s->boot_shared) pe_boot_unclaim(s->boot);
    s->boot_shared = false;
}

/* ---- projects --------------------------------------------------------------------------- */

const PeParamRow *pe_session_remembered(const PeSession *s, int i) { return i >= 0 && i < s->nkept ? &s->kept[i] : NULL; }

bool pe_session_replace(PeSession *s, const char *text, PeTable *table, const PeParamRow *rows, int nrow,
                        const PeSavedEstimate *saved, int nsaved) {
    char *copy = malloc(strlen(text) + 1);
    PeParamRow *kept = malloc((size_t)(nrow + 1) * sizeof *kept);
    PeSavedEstimate *old = malloc((size_t)(nsaved + 1) * sizeof *old);
    if (!copy || !kept || !old) {
        free(copy);
        free(kept);
        free(old);
        return false;
    }
    strcpy(copy, text);
    if (nrow) memcpy(kept, rows, (size_t)nrow * sizeof *kept);
    if (nsaved) memcpy(old, saved, (size_t)nsaved * sizeof *old);
    free(s->text);
    s->text = copy;
    free(s->kept);
    s->kept = kept;
    s->nkept = nrow;
    s->cap_kept = nrow + 1;
    s->nrow = 0; /* these belong to the model that goes */
    pe_table_free(&s->table);
    s->table = *table;
    memset(table, 0, sizeof *table);
    forget_comparison(s);
    rebuild(s);
    s->started = false; /* a fit this cancelled was of other work */
    s->note[0] = 0;
    s->saved = old;
    s->nsaved = nsaved;
    if (nsaved) snprintf(s->saved_note, sizeof s->saved_note, "Fit to work out the results again. They are then compared with those saved in the project.");
    return true;
}

/* Say whether the fit just finished agrees with the estimates of the project. */
static void compare_saved(PeSession *s) {
    if (!s->nsaved) return;
    s->saved_differs = true;
    if (!s->has_stats || !s->stats.intervals_ok) {
        snprintf(s->saved_note, sizeof s->saved_note, "The project was saved with a fit to rely on, but this one is not.");
        return;
    }
    const PeProblem p = problem(s);
    const int n = pe_problem_nfree(&p);
    int found = 0;
    for (int i = 0; i < n; i++) {
        int run;
        const char *name = s->model.sym[s->model.param_sym[pe_problem_slot(&p, i, &run)]].name;
        const char *in = run >= 0 ? s->data.run_names[run] : "";
        for (int k = 0; k < s->nsaved; k++) {
            const PeSavedEstimate *e = &s->saved[k];
            if (strcmp(e->name, name) != 0 || strcmp(e->run, in) != 0) continue;
            found++;
            /* Another start or computer moves the last digits, never as much as this. */
            if (fabs(s->params[i] - e->value) <= 0.01 * fabs(e->se) + 1e-6 * fabs(e->value)) break;
            snprintf(s->saved_note, sizeof s->saved_note,
                     "This fit differs from the one saved in the project: %s%s%s was %.6g and is now %.6g. It may have ended in another minimum.",
                     name, *in ? " of run " : "", in, e->value, s->params[i]);
            return;
        }
    }
    s->saved_differs = found != n || n != s->nsaved;
    snprintf(s->saved_note, sizeof s->saved_note, "%s",
             s->saved_differs ? "The project was saved with results for other parameters." : "The results match the ones saved in the project.");
}

/* ---- examples --------------------------------------------------------------------------- */

int pe_example_count(void) { return pe_examples_count; }

/* The first line of its model, without the comment mark. */
const char *pe_example_title(int i) {
    static char title[120];
    title[0] = 0;
    if (i < 0 || i >= pe_examples_count) return title;
    const char *s = (const char *)pe_examples[i].model;
    while (*s == '#' || *s == ' ') s++;
    snprintf(title, sizeof title, "%.*s", (int)strcspn(s, "\r\n"), s);
    return title;
}

bool pe_session_load_example(PeSession *s, int i) {
    if (i < 0 || i >= pe_examples_count) return false;
    const PeExample *e = &pe_examples[i];
    const PeCsvOptions o = {0, false, false};
    const PeImportOptions replace = {false, false};
    PeRawTable data, params;
    PeDiags d;
    pe_diag_clear(&d);
    bool ok = pe_csv_read(e->data, *e->data_size, e->file, &o, &data, &d);
    if (!ok) return false;
    ok = pe_csv_read(e->params, *e->params_size, "params.csv", &o, &params, &d);
    if (ok) {
        s->nrow = s->nkept = 0; /* start afresh: another model's values may share a name */
        ok = pe_session_import(s, &data, &e->file, 1, &replace, &d);
        pe_session_set_text(s, (const char *)e->model);
        for (int r = 0; r < params.nrow && ok; r++) {
            const PeCell *c = &params.cells[r * params.ncol]; /* name, start, lower, upper */
            for (int k = 0; k < s->nrow; k++) {
                if (strcmp(s->rows[k].name, params.pool + c[0].text) != 0) continue;
                s->rows[k].start = c[1].num;
                if (c[2].kind == PE_CELL_NUM) s->rows[k].lo = c[2].num;
                if (c[3].kind == PE_CELL_NUM) s->rows[k].hi = c[3].num;
            }
        }
        pe_session_params_changed(s, true);
        pe_raw_free(&params);
    }
    pe_raw_free(&data);
    return ok;
}

/* ---- files to save ------------------------------------------------------------------------ */

/* Is this equation used by another one? */
static bool feeds_another(const PeModel *m, const PeSymbol *e) {
    const PeProgram *p = m->prog;
    for (int i = 0; i < p->nst; i++) {
        if (p->st[i].kind != PE_ST_EQUATION) continue;
        for (int n = pe_subtree_first(p, p->st[i].node); n <= p->st[i].node; n++)
            if (p->nodes[n].op == PE_NAME && !strcmp(p->names[p->nodes[n].name], e->name)) return true;
    }
    return false;
}

char *pe_session_template_csv(const PeSession *s) {
    const PeModel *m = &s->model;
    const char *names[PE_MAX_INPUTS + PE_MAX_PARAMS + PE_MAX_EQUATIONS + 2];
    int n = 0;
    bool runs = false;
    if (s->compiled) {
        for (int i = 0; i < m->nsym; i++) {
            const PeSymbol *y = &m->sym[i];
            runs = runs || y->role == PE_PARAM_RUN;
            if (y->role == PE_INPUT || (y->role == PE_PARAM && isnan(s->rows[y->slot].start))) names[n++] = y->name;
        }
        for (int i = 0; i < s->prog.nst; i++) {
            if (s->prog.st[i].kind != PE_ST_OBJECTIVE || s->prog.st[i].weight_name < 0) continue;
            const char *w = s->prog.names[s->prog.st[i].weight_name];
            bool listed = false;
            for (int k = 0; k < n; k++) listed = listed || !strcmp(names[k], w);
            if (!listed) names[n++] = w;
        }
    } else {
        names[n++] = "x";
    }
    const int ninput = n;
    for (int i = 0; i < m->neq && s->compiled; i++) {
        const PeSymbol *e = &m->sym[m->eq_sym[i]];
        if (m->noutput ? e->is_output : !feeds_another(m, e)) names[n++] = e->name;
    }
    if (!s->compiled) names[n++] = "y";

    PeText t = {0};
    for (int r = 0; r < 3; r++) {
        if (runs) pe_text_put(&t, r ? "run%d," : "run,", r);
        for (int i = 0; i < n; i++) {
            if (r == 0) pe_text_put(&t, "%s", names[i]);
            else pe_text_put(&t, i < ninput ? "%d" : "%d.5", r);
            pe_text_put(&t, i + 1 < n ? "," : "\n");
        }
    }
    return pe_text_finish(&t);
}
