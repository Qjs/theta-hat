#include "core/bootstrap.h"
#include "core/likelihood.h"
#include "core/rng.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

struct PeBoot {
    PeProblem p, drawn;   /* the data as measured, and the data set being fitted */
    PeDataset set;        /* of drawn; borrows the inputs and run names */
    PeBootResult r;
    f64 df, scatter;      /* scatter: of the fitted distribution, for weight 1 */
    int npool, nrow;      /* residuals to draw from; rows with measurements */
    PeFit *fit;           /* NULL between refits */
    f64 *numbers;         /* everything below points into this block or the next */
    f64 *x, *lo, *hi, *yhat, *pool, *start, *low, *high;
    int *integers;
    int *rows, *group, *group_n; /* rows with measurements, by run; where each one's group begins and its size */
    int *times;                  /* how often a row was drawn */
    int *run_was, *run_now;      /* runs of the drawn set, and back */
};

/* ---- setting up ------------------------------------------------------------------ */

static bool has_per_run(const PeModel *m) {
    for (int k = 0; k < m->nparam; k++)
        if (m->sym[m->param_sym[k]].role == PE_PARAM_RUN) return true;
    return false;
}

/* Weighted residuals to draw from. A measurement that pulls the curve towards itself leaves a small
 * residual, so each is divided by the square root of 1 - leverage. Then the pool is given mean 0 and
 * the variance of the fit. False without memory or a finite value. */
static bool fill_pool(PeBoot *b, const PeStats *s) {
    const PeDataset *data = b->p.s;
    const int n = b->r.nfree, m = data->nobs;
    f64 *jac = malloc(((size_t)m * (size_t)n + pe_predict_work(&b->p)) * sizeof *jac);
    if (!jac) return false;
    const bool ok = pe_predict(&b->p, b->x, b->yhat, jac, jac + (size_t)m * (size_t)n, NULL);
    f64 mean = 0, square = 0;
    if (b->r.method == PE_BOOT_FITTED) { /* it needs the predictions only */
        free(jac);
        return ok;
    }
    for (int i = 0; i < m && ok; i++) {
        const f64 *g = jac + i * n;
        f64 leverage = 0;
        for (int j = 0; j < n; j++)
            for (int k = 0; k < n; k++) leverage += g[j] * g[k] * s->cov[j * n + k];
        const f64 left = 1 - leverage * data->obs_w[i] / s->s2;
        if (left < 1e-6) continue; /* the curve goes through it whatever its value: it shows no scatter */
        b->pool[b->npool++] = (data->obs_y[i] - b->yhat[i]) * sqrt(data->obs_w[i] / left);
    }
    free(jac);
    for (int i = 0; i < b->npool; i++) mean += b->pool[i] / b->npool;
    for (int i = 0; i < b->npool; i++) {
        b->pool[i] -= mean;
        square += b->pool[i] * b->pool[i] / b->npool;
    }
    for (int i = 0; i < b->npool; i++) b->pool[i] *= sqrt(s->s2 / square);
    return ok && b->npool > 1 && square > 0;
}

static void group_rows(PeBoot *b, bool by_run) {
    const PeDataset *data = b->p.s;
    bool *used = calloc((size_t)data->nrow, sizeof *used);
    if (!used) return; /* nrow stays 0 */
    for (int o = 0; o < data->nobs; o++) used[data->obs_row[o]] = true;
    for (int run = 0; run < (by_run ? data->nrun : 1); run++) {
        const int first = b->nrow;
        for (int i = 0; i < data->nrow; i++)
            if (used[i] && (!by_run || data->row_run[i] == run)) b->rows[b->nrow++] = i;
        for (int k = first; k < b->nrow; k++) {
            b->group[k] = first;
            b->group_n[k] = b->nrow - first;
        }
    }
    free(used);
}

/* Is there anything here to draw from? */
static bool possible(const PeProblem *p, const PeStats *s, PeBootMethod method, PeDiags *d) {
    if (!s || !s->intervals_ok) {
        pe_diag_add(d, 0, 0, 0, "The bootstrap needs a fit with standard errors. %s", s ? s->why_not : "This one did not finish.");
        return false;
    }
    if (method == PE_BOOT_RUN && p->s->nrun < 2) {
        pe_diag_add(d, 0, 0, 0, "To draw whole runs, the data need a run column with at least 2 runs.");
        return false;
    }
    const bool relative = pe_objective_relative(p->m->objective);
    if (method == PE_BOOT_RESIDUAL && relative) {
        pe_diag_add(d, 0, 0, 0, "Residuals of this objective differ in size, so they cannot be exchanged. Draw from the fitted distribution, or draw rows.");
        return false;
    }
    f64 data = 0;
    for (int i = 0; i < p->s->nobs; i++) data = hypot(data, relative ? 1 : p->s->obs_y[i] * sqrt(p->s->obs_w[i]));
    if (sqrt(s->s2 * s->df) <= 1e-9 * data) {
        pe_diag_add(d, 0, 0, 0, "The curve goes through every measurement, so there is no scatter to draw from.");
        return false;
    }
    return true;
}

PeBoot *pe_boot_begin(const PeProblem *p, const f64 *x, const f64 *lo, const f64 *hi, const PeStats *s, const PeBootOptions *o,
                      PeDiags *d) {
    if (!possible(p, s, o->method, d)) return NULL;
    const size_t n = (size_t)pe_problem_nfree(p), m = (size_t)p->s->nobs, rows = (size_t)p->s->nrow, runs = (size_t)p->s->nrun;
    const size_t refits = (size_t)(o->refits > 0 ? CLAMP(o->refits, PE_BOOT_LEAST, PE_BOOT_MOST) : PE_BOOT_DEFAULT);
    PeBoot *b = calloc(1, sizeof *b);
    if (b) {
        b->numbers = calloc((6 + 4 + refits) * n + 4 * m, sizeof *b->numbers);
        b->integers = calloc(2 * m + 5 * rows + 2 * runs + n, sizeof *b->integers);
    }
    if (!b || !b->numbers || !b->integers) {
        pe_boot_free(b);
        pe_diag_add(d, 0, 0, 0, "There is not enough memory for this bootstrap.");
        return NULL;
    }
    b->p = *p;
    b->r = (PeBootResult){.method = o->method, .seed = o->seed, .refits = (int)refits, .nfree = (int)n};
    f64 *at = b->numbers;
    f64 **const by_param[] = {&b->x, &b->lo, &b->hi, &b->start, &b->low, &b->high, &b->r.se, &b->r.bias, &b->r.lo, &b->r.hi};
    for (int i = 0; i < ARRAY_LEN(by_param); i++, at += n) *by_param[i] = at;
    f64 **const by_obs[] = {&b->yhat, &b->pool, &b->set.obs_y, &b->set.obs_w};
    for (int i = 0; i < ARRAY_LEN(by_obs); i++, at += m) *by_obs[i] = at;
    b->r.values = at;
    int *in = b->integers;
    int **const by_row[] = {&b->rows, &b->group, &b->group_n, &b->times, &b->set.row_run};
    for (int i = 0; i < ARRAY_LEN(by_row); i++, in += rows) *by_row[i] = in;
    b->set.obs_row = in, in += m;
    b->set.obs_eq = in, in += m;
    b->run_was = in, in += runs;
    b->run_now = in, in += runs;
    b->r.count = in;

    for (size_t i = 0; i < n; i++) {
        b->x[i] = x[i];
        b->lo[i] = lo ? lo[i] : -INFINITY;
        b->hi[i] = hi ? hi[i] : INFINITY;
        b->r.se[i] = NAN;
    }
    b->df = o->method == PE_BOOT_RUN ? p->s->nrun - 1 : s->df;
    b->set.in = p->s->in;
    b->set.run_names = p->s->run_names;
    b->set.nrow = p->s->nrow;
    b->set.ninput = p->s->ninput;
    b->drawn = (PeProblem){p->m, p->t, &b->set};
    b->scatter = p->m->objective == PE_GAMMA ? 1 / s->s2 : sqrt(s->s2);
    const bool ready = o->method == PE_BOOT_RESIDUAL || o->method == PE_BOOT_FITTED ? fill_pool(b, s) : (group_rows(b, has_per_run(p->m)), b->nrow > 1);
    if (!ready) {
        pe_boot_free(b);
        pe_diag_add(d, 0, 0, 0, "This data has nothing to draw from in that way, or there is not enough memory.");
        return NULL;
    }
    return b;
}

void pe_boot_free(PeBoot *b) {
    if (!b) return;
    pe_fit_free(b->fit);
    free(b->numbers);
    free(b->integers);
    free(b);
}

/* ---- drawing a data set ------------------------------------------------------------- */

/* Every refit has random numbers of its own, so none depends on how the work is divided. */
static u64 stream(u64 seed, int refit) {
    u64 a = (u64)refit, b = seed;
    b = pe_random(&b) ^ pe_random(&a);
    return pe_random(&b);
}

static int pick(u64 *random, int n) { return (int)(pe_random_unit(random) * n); }

static void draw(PeBoot *b, int refit) {
    const PeDataset *data = b->p.s;
    PeDataset *set = &b->set;
    u64 random = stream(b->r.seed, refit);
    const int nobs = data->nobs, nrow = data->nrow, nrun = data->nrun;
    const bool same_rows = b->r.method == PE_BOOT_RESIDUAL || b->r.method == PE_BOOT_FITTED;
    if (same_rows) {
        for (int i = 0; i < nrow; i++) b->times[i] = 1;
    } else {
        memset(b->times, 0, (size_t)nrow * sizeof *b->times);
        if (b->r.method == PE_BOOT_ROW)
            for (int k = 0; k < b->nrow; k++) b->times[b->rows[b->group[k] + pick(&random, b->group_n[k])]]++;
        else {
            memset(b->run_now, 0, (size_t)nrun * sizeof *b->run_now); /* for now, how often each was drawn */
            for (int k = 0; k < nrun; k++) b->run_now[pick(&random, nrun)]++;
            for (int i = 0; i < nrow; i++) b->times[i] = b->run_now[data->row_run[i]];
        }
    }
    /* Runs that were not drawn leave, or their own parameters would have no data. */
    set->nrun = 0;
    for (int run = 0; run < nrun; run++) {
        if (b->r.method == PE_BOOT_RUN && !b->run_now[run]) continue;
        b->run_was[set->nrun] = run;
        b->run_now[run] = set->nrun++;
    }
    for (int i = 0; i < nrow; i++) set->row_run[i] = b->run_now[data->row_run[i]];
    /* A row drawn twice counts double, which for least squares is the same as listing it twice. */
    set->nobs = 0;
    for (int o = 0; o < nobs; o++) {
        const int row = data->obs_row[o], at = set->nobs;
        if (!b->times[row]) continue;
        set->obs_row[at] = row;
        set->obs_eq[at] = data->obs_eq[o];
        set->obs_w[at] = data->obs_w[o] * b->times[row];
        const f64 root = sqrt(data->obs_w[o]);
        if (b->r.method == PE_BOOT_RESIDUAL) set->obs_y[at] = b->yhat[o] + b->pool[pick(&random, b->npool)] / root;
        else if (same_rows) set->obs_y[at] = pe_lik_draw(b->p.m->objective, b->yhat[o], b->scatter / root, &random);
        else set->obs_y[at] = data->obs_y[o];
        set->nobs++;
    }
}

/* Where a parameter of the drawn set is in the full list. own: it belongs to one run. */
static int original(const PeBoot *b, int i, bool *own) {
    int run = -1;
    const int slot = pe_problem_slot(&b->drawn, i, &run);
    *own = run >= 0;
    return pe_problem_free_index(&b->p, slot, run < 0 ? 0 : b->run_was[run]);
}

static bool begin_refit(PeBoot *b) {
    draw(b, b->r.done);
    bool own;
    const int n = pe_problem_nfree(&b->drawn);
    for (int i = 0; i < n; i++) {
        const int j = original(b, i, &own);
        b->start[i] = b->x[j];
        b->low[i] = b->lo[j];
        b->high[i] = b->hi[j];
    }
    PeDiags d;
    pe_diag_clear(&d);
    b->fit = pe_fit_begin(&b->drawn, b->start, b->low, b->high, NULL, &d);
    return b->fit != NULL;
}

static void keep(PeBoot *b) {
    const f64 *x = pe_fit_params(b->fit);
    const int n = pe_problem_nfree(&b->drawn);
    for (int i = 0; i < n; i++) {
        bool own;
        const int j = original(b, i, &own);
        if (own && b->r.method == PE_BOOT_RUN) continue;
        b->r.values[(size_t)j * (size_t)b->r.refits + (size_t)b->r.count[j]++] = x[i];
    }
}

bool pe_boot_step(PeBoot *b, int steps) {
    while (b->r.done < b->r.refits && steps > 0) {
        steps--; /* starting one costs about a step too */
        PeFitStatus st = PE_FIT_DOMAIN;
        if (b->fit || begin_refit(b)) st = pe_fit_step(b->fit, 1);
        if (st == PE_FIT_RUNNING) continue;
        if (st == PE_FIT_CONVERGED) keep(b);
        else b->r.failed++;
        pe_fit_free(b->fit);
        b->fit = NULL;
        b->r.done++;
    }
    return b->r.done == b->r.refits;
}

/* ---- what the refits say -------------------------------------------------------------- */

static int rising(const void *a, const void *b) {
    const f64 x = *(const f64 *)a, y = *(const f64 *)b;
    return (x > y) - (x < y);
}

/* Between the two nearest of n sorted values. */
static f64 quantile(const f64 *v, int n, f64 p) {
    const f64 at = CLAMP(p * (n + 1) - 1, 0, n - 1);
    const int i = MIN((int)at, n - 2);
    return v[i] + (at - i) * (v[i + 1] - v[i]);
}

bool pe_boot_summarise(PeBoot *b, f64 level, PeDiags *w) {
    PeBootResult *r = &b->r;
    const int good = r->done - r->failed;
    if (r->done < r->refits || good < PE_BOOT_LEAST / 2) {
        for (int j = 0; j < r->nfree; j++) r->se[j] = r->bias[j] = r->lo[j] = r->hi[j] = NAN;
        pe_diag_add(w, 0, 0, 0, "Only %d of %d refits succeeded, too few to say anything. Try another way of drawing.", good, r->refits);
        return false;
    }
    const bool few_runs = r->method == PE_BOOT_RUN && b->p.s->nrun < 10;
    if (few_runs)
        pe_diag_add(w, 0, 0, 0, "Drawing whole runs needs about 10 runs or more. With %d runs these intervals are rough.", b->p.s->nrun);
    if (r->failed > 0.05 * r->refits)
        pe_diag_add(w, 0, 0, 0, "%.1f%% of the refits failed. The intervals leave them out, so they may be too narrow.",
                    100.0 * r->failed / r->refits);
    /* Plain percentiles are too narrow for few data. Drawing n rows from n gives a spread that is
     * smaller by the square root of df/n, which residuals were already corrected for, and the
     * percentiles are those that would give Student's t for a straight line. */
    const f64 units = r->method == PE_BOOT_RUN ? b->p.s->nrun : b->p.s->nobs;
    const f64 widen = r->method == PE_BOOT_RESIDUAL || r->method == PE_BOOT_FITTED ? 1 : sqrt(units / b->df);
    const f64 tail = 0.5 * erfc(pe_t_quantile(0.5 + level / 2, b->df) * widen / sqrt(2));
    if (tail * good < 5 && !few_runs)
        pe_diag_add(w, 0, 0, 0, "The limits rest on fewer than 5 of the refits on each side. Use more refits.");
    for (int j = 0; j < r->nfree; j++) {
        f64 *v = r->values + (size_t)j * (size_t)r->refits, mean = 0, square = 0;
        const int n = r->count[j];
        r->se[j] = r->bias[j] = r->lo[j] = r->hi[j] = NAN;
        if (n < 2) continue;
        qsort(v, (size_t)n, sizeof *v, rising);
        for (int k = 0; k < n; k++) mean += (v[k] - b->x[j]) / n; /* about the estimate, for precision */
        for (int k = 0; k < n; k++) square += (v[k] - b->x[j] - mean) * (v[k] - b->x[j] - mean);
        r->bias[j] = mean;
        r->se[j] = sqrt(square / (n - 1)) * widen;
        r->lo[j] = quantile(v, n, tail);
        r->hi[j] = quantile(v, n, 1 - tail);
    }
    return true;
}

const PeBootResult *pe_boot_result(const PeBoot *b) { return &b->r; }
