#include "core/bootstrap.h"
#include "core/likelihood.h"
#include "core/plotdata.h"
#include "core/rng.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { FREE, CLAIMED, GOOD, FAILED }; /* what became of a refit */

struct PeBoot {
    PeProblem p, drawn;   /* the data as measured, and the data set being fitted */
    PeDataset set;        /* of drawn; borrows the inputs and run names */
    PeBootResult r;
    f64 df, error_df;     /* what is left to judge the spread of the refits from, and that of the errors */
    f64 scatter;          /* of the fitted distribution, for weight 1 */
    int npool, nrow;      /* residuals to draw from; rows with measurements */
    PeFit *fit;           /* NULL between refits */
    int now, next;        /* the refit it is for; none before next is free */
    f64 *numbers;         /* everything below points into this block or the next */
    f64 *sets;            /* refits x nfree: each good refit, in order once all have ended; NaN for a parameter it says nothing about */
    f64 *x, *lo, *hi, *yhat, *pool, *start, *low, *high;
    int *integers;
    int *state;                  /* by refit */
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
    if (b->r.method == PE_BOOT_FITTED || pe_objective_relative(b->p.m->objective)) { /* the distribution gives the errors */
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
        b->numbers = calloc((6 + 4 + 2 * refits) * n + 4 * m, sizeof *b->numbers);
        b->integers = calloc(2 * m + 5 * rows + 2 * runs + n + refits, sizeof *b->integers);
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
    b->r.values = at, at += refits * n;
    b->sets = at;
    int *in = b->integers;
    int **const by_row[] = {&b->rows, &b->group, &b->group_n, &b->times, &b->set.row_run};
    for (int i = 0; i < ARRAY_LEN(by_row); i++, in += rows) *by_row[i] = in;
    b->set.obs_row = in, in += m;
    b->set.obs_eq = in, in += m;
    b->run_was = in, in += runs;
    b->run_now = in, in += runs;
    b->r.count = in, in += n;
    b->state = in;

    for (size_t i = 0; i < n; i++) {
        b->x[i] = x[i];
        b->lo[i] = lo ? lo[i] : -INFINITY;
        b->hi[i] = hi ? hi[i] : INFINITY;
        b->r.se[i] = NAN;
    }
    b->df = o->method == PE_BOOT_RUN ? p->s->nrun - 1 : s->df;
    b->error_df = s->df;
    b->set.in = p->s->in;
    b->set.run_names = p->s->run_names;
    b->set.nrow = p->s->nrow;
    b->set.ninput = p->s->ninput;
    b->drawn = (PeProblem){p->m, p->t, &b->set};
    b->scatter = p->m->objective == PE_GAMMA ? 1 / s->s2 : sqrt(s->s2);
    bool ready = fill_pool(b, s); /* rows and runs need it only for the errors of new measurements */
    if (o->method == PE_BOOT_ROW || o->method == PE_BOOT_RUN) {
        group_rows(b, has_per_run(p->m));
        if (!ready) b->npool = 0;
        ready = b->nrow > 1;
    }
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
        set->obs_w[at] = (b->p.m->by_column ? 1 : data->obs_w[o]) * b->times[row]; /* by column, each refit finds its own */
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

static bool begin_refit(PeBoot *b, int refit) {
    draw(b, refit);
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

/* The parameters of the refit that has just ended, in the full list. */
static void read_refit(const PeBoot *b, f64 *set) {
    const f64 *x = pe_fit_params(b->fit);
    const int n = pe_problem_nfree(&b->drawn);
    for (int j = 0; j < b->r.nfree; j++) set[j] = NAN;
    for (int i = 0; i < n; i++) {
        bool own;
        const int j = original(b, i, &own);
        if (!own || b->r.method != PE_BOOT_RUN) set[j] = x[i];
    }
}

/* All refits have ended. They are put in order here, so it does not matter who did which, or when. */
static void collect(PeBoot *b) {
    const size_t n = (size_t)b->r.nfree;
    int good = 0;
    for (int k = 0; k < b->r.refits; k++) {
        if (b->state[k] != GOOD) continue;
        f64 *set = b->sets + (size_t)good++ * n;
        memmove(set, b->sets + (size_t)k * n, n * sizeof *set);
        for (size_t j = 0; j < n; j++)
            if (!isnan(set[j])) b->r.values[j * (size_t)b->r.refits + (size_t)b->r.count[j]++] = set[j];
    }
}

/* Refit k has ended, and its parameters are in place if it succeeded. */
static void ended(PeBoot *b, int k, bool good) {
    b->state[k] = good ? GOOD : FAILED;
    b->r.failed += !good;
    if (++b->r.done == b->r.refits) collect(b);
}

bool pe_boot_step(PeBoot *b, int steps) {
    for (; steps > 0; steps--) { /* starting one costs about a step too */
        if (!b->fit && !pe_boot_claim(b, 1, &b->now)) break;
        PeFitStatus st = PE_FIT_DOMAIN;
        if (b->fit || begin_refit(b, b->now)) st = pe_fit_step(b->fit, 1);
        if (st == PE_FIT_RUNNING) continue;
        if (st == PE_FIT_CONVERGED) read_refit(b, b->sets + (size_t)b->now * (size_t)b->r.nfree);
        pe_fit_free(b->fit);
        b->fit = NULL;
        ended(b, b->now, st == PE_FIT_CONVERGED);
    }
    return b->r.done == b->r.refits;
}

int pe_boot_claim(PeBoot *b, int most, int *from) {
    int n = 0;
    while (b->next < b->r.refits && b->state[b->next] != FREE) b->next++;
    *from = b->next;
    while (n < most && b->next < b->r.refits && b->state[b->next] == FREE) b->state[b->next++] = CLAIMED, n++;
    return n;
}

void pe_boot_unclaim(PeBoot *b) {
    for (int k = 0; k < b->r.refits; k++)
        if (b->state[k] == CLAIMED && !(b->fit && k == b->now)) b->state[k] = FREE;
    b->next = 0;
}

bool pe_boot_put(PeBoot *b, int from, int n, const f64 *results, size_t len) {
    const size_t nfree = (size_t)b->r.nfree, stride = 1 + nfree;
    if (from < 0 || n < 1 || n > b->r.refits - from || len != (size_t)n * stride) return false;
    for (int i = 0; i < n; i++) {
        const f64 *r = results + (size_t)i * stride;
        if (b->state[from + i] != CLAIMED || (b->fit && from + i == b->now) || (r[0] != 0 && r[0] != 1)) return false;
        for (size_t j = 1; j <= nfree && r[0] != 0; j++)
            if (!isfinite(r[j]) && !(isnan(r[j]) && b->r.method == PE_BOOT_RUN)) return false;
    }
    for (int i = 0; i < n; i++) {
        const f64 *r = results + (size_t)i * stride;
        memcpy(b->sets + (size_t)(from + i) * nfree, r + 1, nfree * sizeof *r);
        ended(b, from + i, r[0] != 0);
    }
    return true;
}

bool pe_boot_refit(PeBoot *b, int refit, f64 *set) {
    PeFitStatus st = PE_FIT_DOMAIN;
    pe_fit_free(b->fit);
    b->fit = NULL;
    for (int j = 0; j < b->r.nfree; j++) set[j] = NAN;
    if (begin_refit(b, refit))
        do st = pe_fit_step(b->fit, 1);
        while (st == PE_FIT_RUNNING);
    if (st == PE_FIT_CONVERGED) read_refit(b, set);
    pe_fit_free(b->fit);
    b->fit = NULL;
    return st == PE_FIT_CONVERGED;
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

/* Plain percentiles are too narrow for few data. Drawing n rows from n gives a spread that is smaller
 * by the square root of df/n, which residuals were already corrected for. */
static f64 widen(const PeBoot *b) {
    if (b->r.method == PE_BOOT_RESIDUAL || b->r.method == PE_BOOT_FITTED) return 1;
    return sqrt((b->r.method == PE_BOOT_RUN ? b->p.s->nrun : b->p.s->nobs) / b->df);
}

/* The share of the refits beyond each limit: what would give Student's t for a straight line. */
static f64 tail(const PeBoot *b, f64 level) { return 0.5 * erfc(pe_t_quantile(0.5 + level / 2, b->df) * widen(b) / sqrt(2)); }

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
    const f64 beyond = tail(b, level);
    if (beyond * good < 5 && !few_runs)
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
        r->se[j] = sqrt(square / (n - 1)) * widen(b);
        r->lo[j] = quantile(v, n, beyond);
        r->hi[j] = quantile(v, n, 1 - beyond);
    }
    return true;
}

const PeBootResult *pe_boot_result(const PeBoot *b) { return &b->r; }

/* ---- limits for a curve ----------------------------------------------------------------- */

size_t pe_boot_limits_work(const PeBoot *b) { return 2 * (size_t)b->r.refits + pe_predict_work(&b->p); }

/* A new error for weight 1, or with that of its column, wide times as large as the fit found, added to m or multiplying it. Drawn
 * residuals are blurred a little, keeping their variance: a few of them alone would never show an
 * error larger than any yet seen. */
static f64 new_measurement(const PeBoot *b, f64 m, f64 wide, u64 random) {
    const PeObjective o = b->p.m->objective;
    if (o != PE_LEAST_SQUARES || b->r.method == PE_BOOT_FITTED)
        return pe_lik_draw(o, m, o == PE_GAMMA ? b->scatter / (wide * wide) : b->scatter * wide, &random);
    if (b->npool < 2) return NAN;
    const f64 blur = 1.06 * pow(b->npool, -0.2), drawn = b->pool[pick(&random, b->npool)];
    return m + wide * (drawn + blur * pe_lik_draw(PE_NORMAL, 0, b->scatter, &random)) / sqrt(1 + blur * blur);
}

bool pe_boot_limits(const PeBoot *b, int eq, int run, const f64 *in, f64 level, f64 ci[2], f64 pi[2], f64 *work) {
    const PeModel *m = b->p.m;
    const PeTape *t = b->p.t;
    const int n = b->r.done - b->r.failed, first = eq * (1 + m->nparam);
    ci[0] = ci[1] = pi[0] = pi[1] = NAN;
    if (eq < 0 || eq >= m->neq || run < 0 || run >= b->p.s->nrun || b->r.done < b->r.refits || n < PE_BOOT_LEAST / 2) return false;
    bool inputs[PE_MAX_INPUTS], per_run;
    pe_plot_depends(m, eq, inputs, &per_run);
    if (per_run && b->r.method == PE_BOOT_RUN) return false;
    const bool measured = pe_equation_measured(m, eq), relative = measured && pe_objective_relative(m->objective);
    f64 *curve = work, *one = curve + b->r.refits, *at = one + b->r.refits, *out = at + t->nin, *reg = out + t->nout;
    int index[PE_MAX_PARAMS];
    if (m->ninput) memcpy(at, in, (size_t)m->ninput * sizeof *at);
    for (int j = 0; j < m->nparam; j++) index[j] = pe_problem_free_index(&b->p, j, run);
    f64 middle = 0;
    for (int k = -1; k < n; k++) { /* the estimates first */
        const f64 *x = k < 0 ? b->x : b->sets + (size_t)k * (size_t)b->r.nfree;
        for (int j = 0; j < m->nparam; j++) at[m->ninput + j] = x[index[j]];
        pe_tape_eval(t, at, out, reg);
        const f64 y = out[first];
        if (!isfinite(y) || (k < 0 && relative && !(y > 0))) return false;
        if (k < 0) middle = y;
        else curve[k] = y;
    }
    if (measured) {
        /* As for the parameters, allow for few data: here by widening both parts to what gives
         * Student's t for a straight line with normal errors. */
        const f64 z = pe_lik_quantile(PE_NORMAL, 0.5 + level / 2, 0, 1);
        const f64 wide = widen(b) * pe_t_quantile(0.5 + level / 2, b->df) / z, error = pe_t_quantile(0.5 + level / 2, b->error_df) / z / sqrt(pe_column_weight(&b->p, eq));
        for (int k = 0; k < n; k++) {
            if (relative && !(curve[k] > 0)) {
                one[k] = 0; /* no such distribution: it ranks below every measurement */
                continue;
            }
            const f64 y = relative ? middle * pow(curve[k] / middle, wide) : middle + wide * (curve[k] - middle);
            one[k] = new_measurement(b, y, error, stream(b->r.seed, b->r.refits + k));
        }
        qsort(one, (size_t)n, sizeof *one, rising);
        if (isfinite(one[0])) {
            pi[0] = quantile(one, n, 0.5 - level / 2);
            pi[1] = quantile(one, n, 0.5 + level / 2);
        }
    }
    qsort(curve, (size_t)n, sizeof *curve, rising);
    ci[0] = quantile(curve, n, tail(b, level));
    ci[1] = quantile(curve, n, 1 - tail(b, level));
    if (relative) ci[0] = MAX(ci[0], 0); /* the true curve is above 0, so nothing is lost */
    if (isfinite(pi[0])) { /* the two allow for few data in different ways, which shows near 0 */
        pi[0] = MIN(pi[0], ci[0]);
        pi[1] = MAX(pi[1], ci[1]);
    }
    return true;
}
