#include "engine/engine.h"
#include "core/helptext.h"
#include "core/likelihood.h"
#include "engine/json.h"
#include "import.h"
#include "plot/image.h"
#include "q_util.h"
#include "report.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int run; /* index in the data */
    f64 x[PE_MAX_INPUTS];
    bool set[PE_MAX_INPUTS];
} Point;

struct PeEngine {
    PeSession *s;
    PeImport import;
    PeDiags errors;      /* of requests to the engine itself */
    PeDiags file_errors; /* files that could not become a table */
    PeDiags notes;       /* about the files, harmless */
    bool have_files, bad_point;
    int starts;
    f64 seed;
    Point *points;
    int npoint, cap_point;
    PeJson json;
    u8 *pixels; /* of the last chart; NULL when there is none */
    PeChart chart;
    int width, height;
    char description[1400];
};

PeEngine *pe_engine_new(void) {
    PeEngine *e = calloc(1, sizeof *e);
    if (e) e->s = pe_session_new();
    if (e && !e->s) {
        free(e);
        return NULL;
    }
    if (e) e->starts = 1;
    return e;
}

void pe_engine_free(PeEngine *e) {
    if (!e) return;
    pe_import_clear(&e->import);
    pe_session_free(e->s);
    free(e->points);
    free(e->pixels);
    free(e->json.s);
    free(e);
}

static PeView view(const PeEngine *e) {
    PeView v;
    pe_session_view(e->s, &v);
    return v;
}

static bool any_error(const PeEngine *e) {
    const PeView v = view(e);
    return e->errors.total || e->file_errors.total || v.errors->total || v.data_errors->total;
}

/* ---- input --------------------------------------------------------------------- */

void pe_engine_model(PeEngine *e, const char *text) { pe_session_set_text(e->s, text); }

void pe_engine_file(PeEngine *e, const char *name, const void *bytes, size_t len) {
    e->have_files = true;
    pe_import_add(&e->import, name, bytes, len);
}

bool pe_engine_load(PeEngine *e, char delim, bool decimal_comma, bool first_row_is_data) {
    const PeTable empty = {0};
    e->import.options = (PeCsvOptions){delim, decimal_comma, first_row_is_data};
    pe_import_check(&e->import, &empty);
    e->notes = e->import.notes; /* committing clears them */
    const bool ok = pe_import_commit(&e->import, e->s);
    if (!ok) e->file_errors = e->import.problems;
    return ok;
}

/* "a, b and c", ending in ", ..." when there is not enough room. */
static void list_names(const PeModel *m, const int *sym, int n, char *out, size_t cap) {
    size_t len = 0;
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        const char *name = m->sym[sym[i]].name, *before = !i ? "" : i + 1 < n ? ", " : " and ";
        if (len + strlen(before) + strlen(name) + 6 > cap) {
            snprintf(out + len, cap - len, ", ...");
            return;
        }
        len += (size_t)snprintf(out + len, cap - len, "%s%s", before, name);
    }
}

bool pe_engine_param(PeEngine *e, const char *name, f64 start, f64 lo, f64 hi) {
    const PeView v = view(e);
    if (!v.model) return false; /* the model's own errors say why */
    for (int i = 0; i < pe_session_nparam(e->s); i++) {
        PeParamRow *r = pe_session_param(e->s, i);
        if (strcmp(r->name, name) != 0) continue;
        r->start = start;
        r->lo = isnan(lo) ? -INFINITY : lo;
        r->hi = isnan(hi) ? INFINITY : hi;
        pe_session_params_changed(e->s, true);
        return true;
    }
    char names[140];
    list_names(v.model, v.model->param_sym, v.model->nparam, names, sizeof names);
    pe_diag_add(&e->errors, 0, 0, 0, "%.60s is not a parameter of this model. Its parameters: %s.", name, names[0] ? names : "none");
    return false;
}

/* ---- points -------------------------------------------------------------------- */

/* The run with this label in the data, or -1. Labels are compared whole. */
static int find_run(const PeView *v, const char *label) {
    const int col = pe_table_column(v->table, "run");
    for (int r = 0; col >= 0 && r < v->table->nrow; r++)
        if (!strcmp(pe_table_text(v->table, r, col), label)) return v->data->row_run[r];
    return -1;
}

static bool per_run(const PeModel *m) {
    for (int i = 0; i < m->nparam; i++)
        if (m->sym[m->param_sym[i]].role == PE_PARAM_RUN) return true;
    return false;
}

bool pe_engine_point(PeEngine *e, const char *run) {
    const PeView v = view(e);
    e->bad_point = true;
    if (!v.data) return false; /* reported elsewhere */
    const int at = run ? find_run(&v, run) : 0;
    if (at < 0) {
        pe_diag_add(&e->errors, 0, 0, 0, "Point %d: the data has no run named %.60s.", e->npoint + 1, run);
        return false;
    }
    if (!run && v.data->nrun > 1 && per_run(v.model)) {
        pe_diag_add(&e->errors, 0, 0, 0, "Point %d needs a run, because the model has parameters that differ by run.", e->npoint + 1);
        return false;
    }
    if (e->npoint == e->cap_point) {
        const int cap = e->cap_point ? e->cap_point * 2 : 16;
        Point *bigger = realloc(e->points, (size_t)cap * sizeof *bigger);
        if (!bigger) {
            pe_diag_add(&e->errors, 0, 0, 0, "There is not enough memory for these points.");
            return false;
        }
        e->points = bigger;
        e->cap_point = cap;
    }
    memset(&e->points[e->npoint], 0, sizeof *e->points);
    e->points[e->npoint++].run = at;
    e->bad_point = false;
    return true;
}

bool pe_engine_point_value(PeEngine *e, const char *input, f64 value) {
    const PeView v = view(e);
    if (e->bad_point || !v.model || !e->npoint) return false;
    if (!isfinite(value)) {
        pe_diag_add(&e->errors, 0, 0, 0, "Point %d: %.60s must be a finite number.", e->npoint, input);
        return false;
    }
    for (int k = 0; k < v.model->ninput; k++) {
        if (strcmp(v.model->sym[v.model->input_sym[k]].name, input) != 0) continue;
        e->points[e->npoint - 1].x[k] = value;
        e->points[e->npoint - 1].set[k] = true;
        return true;
    }
    char names[120];
    list_names(v.model, v.model->input_sym, v.model->ninput, names, sizeof names);
    pe_diag_add(&e->errors, 0, 0, 0, "Point %d: %.60s is not an input of this model. Its inputs: %s.", e->npoint, input,
                names[0] ? names : "none");
    return false;
}

/* ---- fitting ------------------------------------------------------------------- */

static void check_seed(PeEngine *e, f64 seed) {
    if (!(seed >= 0 && seed <= 9007199254740992.0 && seed == floor(seed)))
        pe_diag_add(&e->errors, 0, 0, 0, "The seed must be a whole number from 0 to 9007199254740992.");
}

bool pe_engine_fit(PeEngine *e, f64 level, int starts, f64 seed) {
    if (!(level > 0 && level < 1)) pe_diag_add(&e->errors, 0, 0, 0, "The level must be between 0 and 1, such as 0.95.");
    if (starts < 1 || starts > 100) pe_diag_add(&e->errors, 0, 0, 0, "The number of starts must be from 1 to 100.");
    check_seed(e, seed);
    if (any_error(e)) return false;
    e->starts = starts;
    e->seed = seed;
    const char *why = "";
    if (!pe_session_can_fit(e->s, &why)) {
        pe_diag_add(&e->errors, 0, 0, 0, "%s", why);
        return false;
    }
    pe_session_set_level(e->s, level);
    const PeFitOptions o = {.starts = starts, .seed = (u64)seed};
    if (pe_session_fit(e->s, &o))
        while (view(e).fit_status == PE_FIT_RUNNING) pe_session_tick(e->s, 1000);
    if (view(e).params) return true;
    pe_diag_add(&e->errors, 0, 0, 0, "%s", view(e).note);
    return false;
}

static const char *const DRAWS[] = {"residuals", "rows", "runs", "fitted"}; /* by PeBootMethod */

bool pe_engine_bootstrap(PeEngine *e, const char *draw, int refits, f64 seed) {
    if (any_error(e)) return false;
    PeView v = view(e);
    int way = 0;
    if (!strcmp(draw, "auto")) way = v.model->objective == PE_LEAST_SQUARES ? PE_BOOT_RESIDUAL : PE_BOOT_FITTED;
    else
        while (way < ARRAY_LEN(DRAWS) && strcmp(DRAWS[way], draw) != 0) way++;
    if (way == ARRAY_LEN(DRAWS)) pe_diag_add(&e->errors, 0, 0, 0, "The bootstrap must draw auto, residuals, fitted, rows or runs.");
    if (refits < PE_BOOT_LEAST || refits > PE_BOOT_MOST)
        pe_diag_add(&e->errors, 0, 0, 0, "The number of refits must be from %d to %d.", PE_BOOT_LEAST, PE_BOOT_MOST);
    check_seed(e, seed);
    if (any_error(e)) return false;
    if (pe_session_bootstrap(e->s, &(PeBootOptions){(PeBootMethod)way, refits, (u64)seed}))
        while (view(e).boot_running) pe_session_tick(e->s, 1000);
    return view(e).boot != NULL;
}

/* ---- output -------------------------------------------------------------------- */

typedef enum { FROM_MODEL, FROM_DATA, FROM_FILE, FROM_FIT } Source;

static void message(PeJson *j, Source from, const char *text, const PeDiag *d) {
    static const char *const names[] = {"model", "data", "data", "fit"};
    pe_json_open(j, NULL, '{');
    pe_json_str(j, "message", text);
    pe_json_str(j, "source", names[from]);
    if (d && d->line > 0 && from != FROM_FILE) pe_json_int(j, from == FROM_DATA ? "row" : "line", d->line);
    if (d && d->col > 0 && from != FROM_FILE) pe_json_int(j, "column", d->col);
    if (d && d->help) pe_json_str(j, "help", d->help);
    pe_json_close(j, '}');
}

static void messages(PeJson *j, Source from, const PeDiags *d) {
    for (int i = 0; i < d->n; i++) message(j, from, d->items[i].msg, &d->items[i]);
    if (d->total <= d->n) return;
    char more[60];
    snprintf(more, sizeof more, "There are %d more messages like these.", d->total - d->n);
    message(j, from, more, NULL);
}

static bool sound(const PeView *v) { return v->params && v->stats && v->stats->intervals_ok; }

static const char *status_name(const PeEngine *e, const PeView *v) {
    if (any_error(e) || !v->params) return "failed";
    if (v->fit_status == PE_FIT_RANK_DEFICIENT || (v->stats && v->stats->rank < v->stats->nfree)) return "not_determined";
    return v->fit_status == PE_FIT_CONVERGED ? "converged" : "not_converged";
}

/* Why there are no intervals, for the first warning. NULL when a warning of the fit says it already. */
static const char *reason(const PeView *v) {
    if (!v->params || sound(v)) return NULL;
    if (v->fit_status != PE_FIT_CONVERGED && v->fit_status != PE_FIT_RANK_DEFICIENT) return v->note;
    if (v->warnings->n && !(v->stats && v->stats->rank == v->stats->nfree)) return NULL;
    return v->stats && v->stats->why_not[0] ? v->stats->why_not : "Intervals could not be worked out.";
}

static void numbers_of(PeJson *j, const PeTable *t, int col) {
    int n = 0, blank = 0;
    f64 lo = NAN, hi = NAN;
    for (int r = 0; r < t->nrow; r++) {
        const PeCell *c = pe_table_cell(t, r, col);
        blank += c->kind == PE_CELL_BLANK;
        if (c->kind != PE_CELL_NUM) continue;
        if (!n++) lo = hi = c->num;
        lo = MIN(lo, c->num);
        hi = MAX(hi, c->num);
    }
    pe_json_int(j, "numbers", n);
    pe_json_int(j, "blanks", blank);
    pe_json_int(j, "other", t->nrow - n - blank);
    pe_json_num(j, "minimum", lo);
    pe_json_num(j, "maximum", hi);
}

static const char *column_role(const PeModel *m, const char *name, int col) {
    if (!strcmp(name, "run")) return "run";
    if (!m) return "unknown";
    if (m->weight_column == col) return "weight";
    for (int i = 0; i < m->nsym; i++) {
        if (m->sym[i].column != col) continue;
        if (m->sym[i].role == PE_INPUT) return "input";
        if (m->sym[i].is_output) return "output";
    }
    return "unused";
}

static void data_summary(PeJson *j, const PeView *v) {
    const PeTable *t = v->table;
    if (!t->nrow) {
        pe_json_str(j, "data", NULL);
        return;
    }
    pe_json_open(j, "data", '{');
    pe_json_int(j, "rows", t->nrow);
    pe_json_open(j, "runs", '[');
    for (int r = 0; v->data && pe_table_column(t, "run") >= 0 && r < v->data->nrun; r++) pe_json_str(j, NULL, v->data->run_names[r]);
    pe_json_close(j, ']');
    int skipped = 0;
    for (int q = 0; v->data && q < v->model->neq; q++) skipped += v->data->skipped[q];
    pe_json_int(j, "skipped_measurements", skipped);
    pe_json_open(j, "columns", '[');
    for (int c = 0; c < t->ncol; c++) {
        pe_json_open(j, NULL, '{');
        pe_json_str(j, "name", t->names[c]);
        pe_json_str(j, "role", column_role(v->model, t->names[c], c));
        numbers_of(j, t, c);
        pe_json_close(j, '}');
    }
    pe_json_close(j, ']');
    pe_json_close(j, '}');
}

static void parameters(PeEngine *e, PeJson *j) {
    pe_json_open(j, "parameters", '[');
    for (int i = 0; view(e).model && i < pe_session_nparam(e->s); i++) {
        const PeParamRow *r = pe_session_param(e->s, i);
        pe_json_open(j, NULL, '{');
        pe_json_str(j, "name", r->name);
        pe_json_bool(j, "per_run", r->per_run);
        pe_json_num(j, "start", r->start);
        pe_json_num(j, "lower", r->lo);
        pe_json_num(j, "upper", r->hi);
        pe_json_close(j, '}');
    }
    pe_json_close(j, ']');
}

/* What every result begins with. Leaves the list of warnings open. */
static void begin(PeEngine *e, PeJson *j, const PeView *v) {
    j->n = 0;
    j->failed = j->comma = false;
    pe_json_open(j, NULL, '{');
    pe_json_bool(j, "ok", !any_error(e));
    pe_json_open(j, "errors", '[');
    messages(j, FROM_MODEL, v->errors);
    messages(j, FROM_FILE, &e->file_errors);
    messages(j, FROM_DATA, v->data_errors);
    messages(j, FROM_FIT, &e->errors);
    pe_json_close(j, ']');
    pe_json_open(j, "warnings", '[');
    if (!any_error(e)) {
        const char *why = reason(v);
        if (why) message(j, FROM_FIT, why, NULL);
        messages(j, FROM_FIT, v->warnings);
        if (v->boot) messages(j, FROM_FIT, v->boot_warnings);
        if (v->boot_note[0]) {
            char text[360];
            snprintf(text, sizeof text, "There is no bootstrap: %s", v->boot_note);
            message(j, FROM_FIT, text, NULL);
        }
    }
    messages(j, FROM_FILE, &e->notes);
    messages(j, FROM_MODEL, v->hints);
}

static void begin_rest(PeEngine *e, PeJson *j, const PeView *v) {
    pe_json_close(j, ']');
    pe_json_str(j, "engine_version", pe_engine_version());
    pe_json_str(j, "model", pe_session_text(e->s));
    data_summary(j, v);
    parameters(e, j);
}

static const char *finish(PeJson *j) {
    pe_json_close(j, '}');
    return j->failed ? NULL : j->s;
}

const char *pe_engine_check_json(PeEngine *e) {
    PeJson *j = &e->json;
    const PeView v = view(e);
    const PeModel *m = v.model;
    begin(e, j, &v);
    if (m && !e->have_files)
        message(j, FROM_DATA, "No data was given, so names that are data columns are listed as parameters.", NULL);
    begin_rest(e, j, &v);
    pe_json_open(j, "inputs", '[');
    for (int i = 0; m && i < m->ninput; i++) pe_json_str(j, NULL, m->sym[m->input_sym[i]].name);
    pe_json_close(j, ']');
    for (int measured = 1; measured >= 0; measured--) {
        pe_json_open(j, measured ? "outputs" : "sub_equations", '[');
        for (int i = 0; m && i < m->neq; i++)
            if (m->sym[m->eq_sym[i]].is_output == (measured == 1)) pe_json_str(j, NULL, m->sym[m->eq_sym[i]].name);
        pe_json_close(j, ']');
    }
    pe_json_open(j, "fixed", '[');
    for (int i = 0; m && i < m->nsym; i++) {
        if (m->sym[i].role != PE_FIXED) continue;
        pe_json_open(j, NULL, '{');
        pe_json_str(j, "name", m->sym[i].name);
        pe_json_num(j, "value", m->sym[i].fixed);
        pe_json_close(j, '}');
    }
    pe_json_close(j, ']');
    const char *why = "";
    const bool ready = pe_session_can_fit(e->s, &why) && !any_error(e);
    pe_json_bool(j, "ready", ready);
    pe_json_str(j, "why_not", ready ? NULL : why[0] ? why : "Correct the errors first.");
    return finish(j);
}

static void estimates(PeJson *j, const PeView *v) {
    const PeProblem p = {v->model, v->tape, v->data};
    pe_json_open(j, "estimates", '[');
    for (int i = 0; i < pe_problem_nfree(&p); i++) {
        int run;
        const int slot = pe_problem_slot(&p, i, &run);
        pe_json_open(j, NULL, '{');
        pe_json_str(j, "name", v->model->sym[v->model->param_sym[slot]].name);
        pe_json_str(j, "run", run < 0 ? NULL : v->data->run_names[run]);
        pe_json_num(j, "value", v->params[i]);
        if (sound(v)) {
            pe_json_num(j, "standard_error", v->stats->se[i]);
            pe_json_num(j, "lower", v->stats->lo[i]);
            pe_json_num(j, "upper", v->stats->hi[i]);
        }
        pe_json_close(j, '}');
    }
    pe_json_close(j, ']');
}

static void bootstrap(PeJson *j, const PeView *v) {
    const PeBootResult *b = v->boot;
    const PeProblem p = {v->model, v->tape, v->data};
    char text[600];
    if (!b) return;
    pe_report_boot_verdict(v, text, sizeof text);
    pe_json_open(j, "bootstrap", '{');
    pe_json_str(j, "draw", DRAWS[b->method]);
    pe_json_int(j, "refits", b->refits);
    pe_json_int(j, "failed", b->failed);
    pe_json_num(j, "seed", (f64)b->seed);
    pe_json_str(j, "summary", text);
    pe_json_open(j, "estimates", '[');
    for (int i = 0; i < b->nfree; i++) {
        int run;
        const int slot = pe_problem_slot(&p, i, &run);
        pe_json_open(j, NULL, '{');
        pe_json_str(j, "name", v->model->sym[v->model->param_sym[slot]].name);
        pe_json_str(j, "run", run < 0 ? NULL : v->data->run_names[run]);
        pe_json_num(j, "bias", b->bias[i]);
        pe_json_num(j, "standard_error", b->se[i]);
        pe_json_num(j, "lower", b->lo[i]);
        pe_json_num(j, "upper", b->hi[i]);
        pe_json_close(j, '}');
    }
    pe_json_close(j, ']');
    pe_json_close(j, '}');
}

/* How the fit went, in a sentence that starts with the status. */
static void summarize(const PeView *v, const char *status, char *text, size_t cap) {
    const char *why = reason(v);
    if (!why) why = v->warnings->n ? v->warnings->items[0].msg : "";
    if (!strcmp(status, "failed")) snprintf(text, cap, "Failed: there is no result. See the errors.");
    else if (!strcmp(status, "not_determined")) snprintf(text, cap, "Not determined: %s No intervals are given.", why);
    else if (!strcmp(status, "not_converged")) snprintf(text, cap, "Not converged: %s No intervals are given.", why);
    else if (!sound(v)) snprintf(text, cap, "Converged, but without intervals: %s", why);
    else snprintf(text, cap, "%s%s%s", v->note, *why ? " Warning: " : "", why);
}

/* Without a result only the status and the reason. The report lists at most max_points measurements. */
static bool outcome(PeEngine *e, PeJson *j, const PeView *v, const char *status, int max_points) {
    char text[400];
    summarize(v, status, text, sizeof text);
    pe_json_str(j, "status", status);
    pe_json_str(j, "summary", text);
    pe_json_num(j, "level", v->level);
    pe_json_int(j, "starts", e->starts);
    pe_json_num(j, "seed", e->seed);
    if (!strcmp(status, "failed")) return false;
    estimates(j, v);
    bootstrap(j, v);
    char *report = pe_report(e->s, false, max_points);
    if (report) pe_json_str(j, "report", report);
    else j->failed = true;
    free(report);
    return true;
}

static void fit_result(PeEngine *e, PeJson *j, int max_points) {
    const PeView v = view(e);
    begin(e, j, &v);
    begin_rest(e, j, &v);
    if (outcome(e, j, &v, status_name(e, &v), max_points)) {
        const bool relative = pe_objective_relative(v.model->objective); /* its residuals are not in the units of the data */
        const bool by_column = v.model->by_column, plain = !relative && !by_column;
        if (plain) pe_json_num(j, "sum_of_squares", v.sse);
        pe_json_int(j, "iterations", v.iterations);
        if (v.stats) {
            pe_json_num(j, "degrees_of_freedom", v.stats->df);
            if (plain) pe_json_num(j, "residual_sd", sqrt(v.stats->s2));
            if (by_column) {
                const PeProblem p = {v.model, v.tape, v.data};
                pe_json_open(j, "residual_sds", '[');
                for (int eq = 0; eq < v.model->neq; eq++) {
                    if (!pe_equation_measured(v.model, eq)) continue;
                    pe_json_open(j, NULL, '{');
                    pe_json_str(j, "name", pe_equation_name(v.model, eq));
                    pe_json_num(j, "value", pe_column_sd(&p, v.stats, eq));
                    pe_json_close(j, '}');
                }
                pe_json_close(j, ']');
            }
        }
        if (sound(&v)) {
            pe_json_num(j, "log_likelihood", v.stats->loglik);
            pe_json_num(j, "aicc", v.stats->aicc);
        }
        PeReportRow row;
        if (pe_report_scatter_row(&v, &row)) {
            pe_json_open(j, "scatter", '{');
            pe_json_str(j, "name", row.label);
            pe_json_num(j, "value", v.stats->scatter);
            pe_json_num(j, "standard_error", v.stats->scatter_se);
            pe_json_num(j, "lower", v.stats->scatter_lo);
            pe_json_num(j, "upper", v.stats->scatter_hi);
            pe_json_close(j, '}');
        }
        if (sound(&v)) {
            const int n = v.stats->nfree;
            pe_json_open(j, "correlation", '['); /* rows and columns in the order of the estimates */
            for (int a = 0; a < n; a++) {
                pe_json_open(j, NULL, '[');
                for (int b = 0; b < n; b++) pe_json_num(j, NULL, v.stats->corr[a * n + b]);
                pe_json_close(j, ']');
            }
            pe_json_close(j, ']');
        }
    }
}

const char *pe_engine_fit_json(PeEngine *e) {
    fit_result(e, &e->json, 20);
    return finish(&e->json);
}

/* ---- charts -------------------------------------------------------------------- */

static const char *const KINDS[] = {"fit", "equation", "residuals", "sensitivity"};

/* Fill in slots for the names, taking the first that suits where none is given. */
static bool choose(PeEngine *e, const PeView *v, const PeEngineChart *want, PeChart *c) {
    const PeModel *m = v->model;
    char names[120];
    int kind = 0;
    while (kind < 4 && strcmp(KINDS[kind], want->kind) != 0) kind++;
    if (kind == 4) {
        pe_diag_add(&e->errors, 0, 0, 0, "The kind of chart must be fit, equation, residuals or sensitivity.");
        return false;
    }
    c->kind = (PeChartKind)kind;
    c->eq = -1;
    for (int i = 0; i < m->neq && c->eq < 0; i++)
        if (want->equation ? !strcmp(pe_equation_name(m, i), want->equation) : pe_equation_measured(m, i) == (c->kind != PE_CHART_EQUATION))
            c->eq = i;
    if (c->eq < 0) {
        list_names(m, m->eq_sym, m->neq, names, sizeof names);
        if (want->equation)
            pe_diag_add(&e->errors, 0, 0, 0, "%.60s is not an equation of this model. Its equations: %s.", want->equation, names);
        else pe_diag_add(&e->errors, 0, 0, 0, "Every equation of this model is measured. Use the kind fit, or name an equation.");
        return false;
    }
    if (c->kind == PE_CHART_RESIDUALS && (!want->x_axis || !strcmp(want->x_axis, "predicted"))) {
        c->input = -1;
        return true;
    }
    bool matters[PE_MAX_INPUTS], per;
    pe_plot_depends(m, c->eq, matters, &per);
    for (int k = 0; k < m->ninput; k++) {
        c->input = k;
        if (want->x_axis ? !strcmp(pe_input_name(m, k), want->x_axis) : matters[k]) return true;
    }
    list_names(m, m->input_sym, m->ninput, names, sizeof names);
    if (want->x_axis)
        pe_diag_add(&e->errors, 0, 0, 0, "%.60s is not an input of this model. Its inputs: %s.", want->x_axis, names[0] ? names : "none");
    else pe_diag_add(&e->errors, 0, 0, 0, "%s uses no input, so there is no axis to draw it against.", pe_equation_name(m, c->eq));
    return false;
}

/* What must be read together with the picture. True when it is a warning. */
static bool caption(const PeEngine *e, const PeView *v, const PeChart *c, const PeChartInfo *info, char *out, size_t cap) {
    const bool curves = c->kind == PE_CHART_FIT || c->kind == PE_CHART_EQUATION, warn = !sound(v);
    size_t len = 0;
    char from[60] = "", gaps[200] = "";
    if (info->boot) snprintf(from, sizeof from, " from %d bootstrap refits", v->boot->refits - v->boot->failed);
    if (info->boot) pe_chart_gaps(v, c, gaps, sizeof gaps);
    out[0] = 0;
    if (warn) {
        summarize(v, status_name(e, v), out, cap);
    } else if (info->no_band) {
        snprintf(out, cap, "%s", gaps);
    } else if (curves && c->ci) {
        snprintf(out, cap, "%g%% pointwise bands%s. Darker: the curve itself.%s%s%s", v->level * 100, from,
                 c->pi && pe_equation_measured(v->model, c->eq) ? " Lighter: one new measurement." : "", gaps[0] ? " " : "", gaps);
    }
    len = strlen(out);
    if (c->kind == PE_CHART_SENSITIVITY && len < cap)
        snprintf(out + len, cap - len, "%s%s%s%sEach parameter times the slope with respect to it.", len ? " " : "",
                 info->series[c->series].label[0] ? "At " : "", info->series[c->series].label, info->series[c->series].label[0] ? ". " : "");
    if (c->kind == PE_CHART_RESIDUALS && len < cap)
        snprintf(out + len, cap - len, "%s%s", len ? " " : "",
                 v->model->weight_column >= 0             ? "Measured minus predicted, times the square root of the weight."
                 : v->model->objective == PE_LOGNORMAL ? "The logarithm of measured over predicted."
                 : v->model->objective == PE_GAMMA     ? "Measured minus predicted, over predicted."
                                                       : "Measured minus predicted.");
    len = strlen(out);
    if (curves && info->total > info->n && len < cap)
        snprintf(out + len, cap - len, "%sShowing the first %d of %d curves.", len ? " " : "", info->n, info->total);
    return warn;
}

const u8 *pe_engine_chart(PeEngine *e, const PeEngineChart *want) {
    free(e->pixels);
    e->pixels = NULL;
    const PeView v = view(e);
    PeChart c = {0};
    if (any_error(e)) return NULL;
    if (!v.params) {
        pe_diag_add(&e->errors, 0, 0, 0, "A chart needs a fit.");
        return NULL;
    }
    if (!choose(e, &v, want, &c)) return NULL;
    c.ci = want->bands;
    c.pi = want->bands && v.model->weight_column < 0; /* weight 1 is often far from the weights in the data */
    c.boot = want->bands;
    pe_chart_forget();
    PeChartInfo info = {0};
    if (c.input >= 0 && c.kind != PE_CHART_RESIDUALS) {
        pe_chart_bands(&v, &c, INFINITY);
        info = pe_chart_prepare(&v, &c);
    }
    if (c.kind == PE_CHART_SENSITIVITY && (want->curve < 1 || want->curve > info.n)) {
        pe_diag_add(&e->errors, 0, 0, 0, "The curve must be from 1 to %d.", info.n);
        return NULL;
    }
    if (c.kind == PE_CHART_SENSITIVITY) {
        c.series = want->curve - 1;
        info = pe_chart_prepare(&v, &c);
    }
    char about[600];
    const bool warn = caption(e, &v, &c, &info, about, sizeof about);
    char *d = e->description;
    const size_t cap = sizeof e->description;
    size_t len = (size_t)snprintf(d, cap, "%s against %s", pe_equation_name(v.model, c.eq),
                                  c.input < 0 ? "its predicted value" : pe_input_name(v.model, c.input));
    if (c.kind == PE_CHART_FIT || c.kind == PE_CHART_EQUATION) {
        len += (size_t)snprintf(d + len, cap - len, ", %d curve%s", info.n, info.n == 1 ? "" : "s");
        for (int i = 0; i < info.n && info.n > 1 && len < 700; i++)
            len += (size_t)snprintf(d + len, cap - len, "%s%s", i ? "; " : ": ", info.series[i].label);
    }
    snprintf(d + len, cap - len, ".%s%s", about[0] ? " " : "", about);
    e->chart = c;
    e->width = want->width;
    e->height = want->height;
    e->pixels = pe_image_chart(&v, &c, about[0] ? about : NULL, warn, want->width, want->height, want->dark, &e->errors);
    return e->pixels;
}

const char *pe_engine_chart_json(PeEngine *e) {
    PeJson *j = &e->json;
    fit_result(e, j, 0);
    if (!e->pixels) {
        pe_json_str(j, "chart", NULL);
        return finish(j);
    }
    const PeModel *m = view(e).model;
    pe_json_open(j, "chart", '{');
    pe_json_str(j, "kind", KINDS[e->chart.kind]);
    pe_json_str(j, "equation", pe_equation_name(m, e->chart.eq));
    pe_json_str(j, "x_axis", e->chart.input < 0 ? "predicted" : pe_input_name(m, e->chart.input));
    pe_json_int(j, "width", e->width);
    pe_json_int(j, "height", e->height);
    pe_json_str(j, "description", e->description);
    pe_json_close(j, '}');
    return finish(j);
}

static void limits(PeJson *j, const char *lower, const char *upper, const f64 *two) {
    if (!isfinite(two[0]) || !isfinite(two[1])) return;
    pe_json_num(j, lower, two[0]);
    pe_json_num(j, upper, two[1]);
}

const char *pe_engine_predict_json(PeEngine *e) {
    PeJson *j = &e->json;
    const PeView v = view(e);
    const PeModel *m = v.model;
    for (int i = 0; i < e->npoint && m; i++)
        for (int k = 0; k < m->ninput; k++)
            if (!e->points[i].set[k] && !e->errors.total)
                pe_diag_add(&e->errors, 0, 0, 0, "Point %d needs a value for %s.", i + 1, m->sym[m->input_sym[k]].name);
    if (!e->npoint && !any_error(e)) pe_diag_add(&e->errors, 0, 0, 0, "Give at least one point to predict at.");

    const char *status = status_name(e, &v);
    const bool good = strcmp(status, "failed") != 0;
    const size_t neq = m ? (size_t)m->neq : 0, cells = good ? (size_t)e->npoint * neq : 0;
    f64 *y = malloc((5 * cells + 1) * sizeof *y), *ci = y + cells, *pi = ci + 2 * cells;
    if (!y) return NULL;
    bool computed = good;
    const PeProblem p = {m, v.tape, v.data};
    for (size_t c = 0; c < cells && computed; c++) {
        const Point *at = &e->points[c / neq];
        const PeBandRequest r = {(int)(c % neq), -1, at->run, at->x, 0, 0, 1};
        computed = pe_band(&p, v.params, sound(&v) ? v.stats : NULL, v.level, &r, NULL, y + c, ci + 2 * c, pi + 2 * c, NULL);
    }
    f64 *work = v.boot && computed ? malloc(pe_boot_limits_work(v.boot_fits) * sizeof *work) : NULL;
    if (good && (!computed || (v.boot && !work))) {
        free(y);
        return NULL;
    }
    for (size_t c = 0; c < cells && work; c++)
        pe_boot_limits(v.boot_fits, (int)(c % neq), e->points[c / neq].run, e->points[c / neq].x, v.level, ci + 2 * c, pi + 2 * c, work);
    free(work);

    begin(e, j, &v);
    int gaps = 0;
    for (size_t c = 0; c < cells; c++) {
        if (isfinite(y[c]) || gaps++ >= 20) continue;
        char text[160];
        snprintf(text, sizeof text, "%s has no finite value at point %d.", m->sym[m->eq_sym[c % neq]].name, (int)(c / neq) + 1);
        message(j, FROM_FIT, text, NULL);
    }
    int bare = 0; /* values without limits, which the bootstrap could not give */
    for (size_t c = 0; c < cells && v.boot; c++) {
        if (!isfinite(y[c]) || isfinite(ci[2 * c]) || bare++ >= 20) continue;
        char text[160];
        snprintf(text, sizeof text, "The bootstrap gives no limits for %s at point %d.", m->sym[m->eq_sym[c % neq]].name, (int)(c / neq) + 1);
        message(j, FROM_FIT, text, NULL);
    }
    if (bare > 20) message(j, FROM_FIT, "The bootstrap gives no limits at more points.", NULL);
    if (gaps > 20) message(j, FROM_FIT, "More points have no finite value; their values are null.", NULL);
    if (good && sound(&v) && m->weight_column >= 0)
        message(j, FROM_FIT, "No limits are given for a new measurement, because its weight is not known.", NULL);
    begin_rest(e, j, &v);
    outcome(e, j, &v, status, 0);
    if (good && sound(&v)) pe_json_str(j, "intervals_from", v.boot ? "bootstrap" : "fit");
    pe_json_open(j, "predictions", '[');
    for (size_t c = 0; c < cells; c++) {
        const Point *at = &e->points[c / neq];
        const PeSymbol *q = &m->sym[m->eq_sym[c % neq]];
        if (c % neq == 0) {
            pe_json_open(j, NULL, '{');
            pe_json_open(j, "inputs", '{');
            for (int k = 0; k < m->ninput; k++) pe_json_num(j, m->sym[m->input_sym[k]].name, at->x[k]);
            pe_json_close(j, '}');
            pe_json_str(j, "run", per_run(m) ? v.data->run_names[at->run] : NULL);
            pe_json_open(j, "equations", '[');
        }
        pe_json_open(j, NULL, '{');
        pe_json_str(j, "equation", q->name);
        pe_json_bool(j, "measured", q->is_output);
        pe_json_num(j, "value", y[c]);
        limits(j, "confidence_lower", "confidence_upper", ci + 2 * c);
        if (m->weight_column < 0) limits(j, "prediction_lower", "prediction_upper", pi + 2 * c);
        pe_json_close(j, '}');
        if (c % neq == neq - 1) {
            pe_json_close(j, ']');
            pe_json_close(j, '}');
        }
    }
    pe_json_close(j, ']');
    free(y);
    return finish(j);
}

const PeSession *pe_engine_session(const PeEngine *e) { return e->s; }

const char *pe_engine_help(const char *topic) {
    if (!strcmp(topic, "data-format")) return (const char *)pe_help_data_format;
    if (!strcmp(topic, "model-language")) return (const char *)pe_help_model_language;
    return NULL;
}

const char *pe_engine_version(void) { return PE_VERSION; }
