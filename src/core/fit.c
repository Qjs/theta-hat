#include "core/fit.h"
#include "core/likelihood.h"
#include "core/linalg.h"
#include "core/rng.h"
#include "q_util.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DEFAULT_ITERATIONS = 200, MAX_STARTS = 1000 };

/* ---- parameters and predictions ------------------------------------------- */

static bool per_run(const PeProblem *p, int slot) { return p->m->sym[p->m->param_sym[slot]].role == PE_PARAM_RUN; }

/* Free index of each slot for run 0. */
static int layout(const PeProblem *p, int base[PE_MAX_PARAMS]) {
    int n = 0;
    for (int s = 0; s < p->m->nparam; s++)
        if (!per_run(p, s)) base[s] = n++;
    for (int s = 0; s < p->m->nparam; s++)
        if (per_run(p, s)) {
            base[s] = n;
            n += p->s->nrun;
        }
    return n;
}

int pe_problem_nfree(const PeProblem *p) {
    int base[PE_MAX_PARAMS];
    return layout(p, base);
}

int pe_problem_free_index(const PeProblem *p, int slot, int run) {
    int base[PE_MAX_PARAMS];
    layout(p, base);
    return base[slot] + (per_run(p, slot) ? run : 0);
}

int pe_problem_slot(const PeProblem *p, int i, int *run) {
    int base[PE_MAX_PARAMS];
    layout(p, base);
    for (int s = 0; s < p->m->nparam; s++) {
        const int count = per_run(p, s) ? p->s->nrun : 1;
        if (i < base[s] || i >= base[s] + count) continue;
        if (run) *run = per_run(p, s) ? i - base[s] : -1;
        return s;
    }
    return -1;
}

void pe_problem_free_name(const PeProblem *p, int i, char *buf, size_t cap) {
    int run = -1;
    const int slot = pe_problem_slot(p, i, &run);
    const char *name = slot < 0 ? "?" : p->m->sym[p->m->param_sym[slot]].name;
    if (run < 0) snprintf(buf, cap, "%s", name);
    else snprintf(buf, cap, "%s [%s]", name, p->s->run_names[run]);
}

size_t pe_predict_work(const PeProblem *p) { return (size_t)pe_tape_nreg(p->t) + (size_t)p->t->nout + (size_t)p->t->nin; }

bool pe_predict(const PeProblem *p, const f64 *free, f64 *yhat, f64 *jac, f64 *work, int *bad_obs) {
    const PeModel *m = p->m;
    const PeDataset *s = p->s;
    int base[PE_MAX_PARAMS];
    const int nfree = layout(p, base), stride = 1 + m->nparam;
    f64 *in = work, *out = in + p->t->nin, *reg = out + p->t->nout;
    int bad = -1, row = -1;
    if (jac) memset(jac, 0, (size_t)s->nobs * (size_t)nfree * sizeof *jac);
    for (int i = 0; i < s->nobs; i++) {
        if (s->obs_row[i] != row) { /* measurements of one row sit together */
            row = s->obs_row[i];
            memcpy(in, s->in + row * m->ninput, (size_t)m->ninput * sizeof *in);
            for (int k = 0; k < m->nparam; k++) in[m->ninput + k] = free[base[k] + (per_run(p, k) ? s->row_run[row] : 0)];
            pe_tape_eval(p->t, in, out, reg);
        }
        const f64 *y = out + s->obs_eq[i] * stride;
        bool ok = isfinite(y[0]);
        yhat[i] = y[0];
        for (int k = 0; k < m->nparam && jac; k++) {
            jac[i * nfree + base[k] + (per_run(p, k) ? s->row_run[row] : 0)] = y[1 + k];
            ok = ok && isfinite(y[1 + k]);
        }
        if (!ok && bad < 0) bad = i;
    }
    if (bad >= 0 && bad_obs) *bad_obs = bad;
    return bad < 0;
}

/* Length of column j, safe from overflow and underflow. */
static f64 column_length(const f64 *A, int m, int n, int j) {
    f64 big = 0, sum = 0;
    for (int i = 0; i < m; i++) big = fmax(big, fabs(A[i * n + j]));
    if (big == 0 || !isfinite(big)) return big;
    for (int i = 0; i < m; i++) {
        const f64 v = A[i * n + j] / big;
        sum += v * v;
    }
    return big * sqrt(sum);
}

/* The size against which rounding in the residuals is judged. */
static f64 data_length(const PeProblem *p) {
    const PeDataset *s = p->s;
    const bool relative = pe_objective_relative(p->m->objective);
    f64 sum = 0;
    for (int i = 0; i < s->nobs; i++) sum = hypot(sum, sqrt(s->obs_w[i]) * (relative ? 1 : s->obs_y[i]));
    return sum;
}

int pe_scaled_svd(const PeProblem *p, const f64 *free, const f64 *yhat, f64 *jac, f64 *norm, f64 *s, f64 *V) {
    const int m = p->s->nobs, n = pe_problem_nfree(p);
    const f64 least = 1e-10 * data_length(p);
    const bool relative = pe_objective_relative(p->m->objective);
    for (int i = 0; i < m; i++) {
        const f64 w = sqrt(p->s->obs_w[i]) / (relative ? yhat[i] : 1);
        for (int j = 0; j < n; j++) jac[i * n + j] *= w;
    }
    for (int j = 0; j < n; j++) {
        norm[j] = column_length(jac, m, n, j);
        if (norm[j] * fmax(fabs(free[j]), 1) < least) norm[j] = 0;
        for (int i = 0; i < m; i++) jac[i * n + j] = norm[j] > 0 ? jac[i * n + j] / norm[j] : 0;
    }
    pe_svd(jac, m, n, s, V);
    int rank = 0;
    while (rank < n && s[rank] > 1e-10 * s[0]) rank++;
    return rank;
}

/* ---- Levenberg-Marquardt ---------------------------------------------------- */

struct PeFit {
    PeProblem p;
    int n, m; /* free parameters, measurements */
    int max_iter, starts, start; /* start: the one being fitted */
    PeFitStatus status;
    bool placed; /* the current start has been evaluated */
    int iter, total_iter, bad_obs;
    f64 data;                     /* length of the weighted data */
    f64 sse, lambda, grow, slope; /* slope: largest cosine between residuals and a free column */
    bool have_best;
    f64 best_sse, best_bad;
    PeFitStatus best_status;
    /* by_column only: own is the data with weights of our own, base / var of the column. */
    PeDataset own;
    const f64 *base;
    f64 var[PE_MAX_EQUATIONS], best_var[PE_MAX_EQUATIONS], count[PE_MAX_EQUATIONS];
    bool again; /* the weights have changed: go on from here */
    bool no_scatter;
    f64 *block; /* everything below points into it */
    f64 *x, *trial, *best, *lo, *hi, *g, *scale, *delta, *seeds;
    f64 *J, *Jt, *r, *rt, *A, *b, *work;
};

/* Spread extra starts evenly: each parameter's range is cut into as many parts as there are
 * starts, and every part is used once, in random order. */
static void spread_starts(PeFit *f, u64 seed) {
    const int count = f->starts - 1;
    int order[MAX_STARTS];
    for (int j = 0; j < f->n; j++) {
        for (int k = 0; k < count; k++) order[k] = k;
        for (int k = count - 1; k > 0; k--) {
            const int o = (int)(pe_random(&seed) % (u64)(k + 1)), t = order[k];
            order[k] = order[o];
            order[o] = t;
        }
        for (int k = 0; k < count; k++) {
            const f64 part = (order[k] + pe_random_unit(&seed)) / count;
            f->seeds[k * f->n + j] = fmin(f->hi[j], fmax(f->lo[j], f->lo[j] * (1 - part) + f->hi[j] * part));
        }
    }
}

static bool acceptable(const PeProblem *p, int n, const f64 *start, const f64 *lo, const f64 *hi, int starts,
                       PeDiags *d) {
    const int before = d->total;
    int count[PE_MAX_EQUATIONS] = {0};
    for (int i = 0; i < p->s->nobs; i++) count[p->s->obs_eq[i]]++;
    for (int e = 0; e < p->m->neq && p->m->by_column; e++)
        if (count[e] == 1 || count[e] == 2)
            pe_diag_add(d, 0, 0, 0, "%s has %d measured value%s. weights by_column needs at least 3 in each column to judge its scatter.",
                        pe_equation_name(p->m, e), count[e], count[e] == 1 ? "" : "s");
    if (n < 1) pe_diag_add(d, 0, 0, 0, "The model has no parameters to fit.");
    if (n > PE_MAX_PARAMS)
        pe_diag_add(d, 0, 0, 0, "This fit has %d parameters, counting one for each run. The limit is %d.", n, PE_MAX_PARAMS);
    if (d->total != before) return false;
    for (int i = 0; i < n; i++) {
        char name[2 * PE_NAME_CAP + 4];
        pe_problem_free_name(p, i, name, sizeof name);
        const f64 l = lo ? lo[i] : -INFINITY, h = hi ? hi[i] : INFINITY;
        if (!isfinite(start[i])) pe_diag_add(d, 0, 0, 0, "Set a start value for %s.", name);
        else if (!(l <= h)) pe_diag_add(d, 0, 0, 0, "The lower bound of %s is above its upper bound.", name);
        else if (start[i] < l || start[i] > h) pe_diag_add(d, 0, 0, 0, "The start value of %s is outside its bounds.", name);
        else if (starts > 1 && (!isfinite(l) || !isfinite(h)))
            pe_diag_add(d, 0, 0, 0, "Several starts need a lower and an upper value: set both bounds of %s.", name);
    }
    return d->total == before;
}

/* ---- weights by column ---- */

static void set_weights(PeFit *f) {
    for (int i = 0; i < f->m; i++) f->own.obs_w[i] = f->base[i] / f->var[f->own.obs_eq[i]];
    f->data = data_length(&f->p);
}

/* Begin with the variance of the measurements themselves, which has the right units. */
static void begin_columns(PeFit *f, const PeDataset *s, f64 *w) {
    f64 mean[PE_MAX_EQUATIONS] = {0}, size[PE_MAX_EQUATIONS] = {0};
    f->own = *s;
    f->base = s->obs_w;
    f->own.obs_w = w;
    f->p.s = &f->own;
    memset(f->count, 0, sizeof f->count);
    memset(f->var, 0, sizeof f->var);
    for (int i = 0; i < f->m; i++) {
        const int e = s->obs_eq[i];
        f->count[e] += f->base[i];
        mean[e] += (s->obs_y[i] - mean[e]) * f->base[i] / f->count[e];
        size[e] = fmax(size[e], fabs(s->obs_y[i]));
    }
    for (int i = 0; i < f->m; i++) {
        const int e = s->obs_eq[i];
        f->var[e] += pow(s->obs_y[i] - mean[e], 2) * f->base[i] / f->count[e];
    }
    for (int e = 0; e < PE_MAX_EQUATIONS; e++)
        if (!(f->var[e] > 0) || !isfinite(f->var[e])) f->var[e] = size[e] > 0 && isfinite(size[e] * size[e]) ? size[e] * size[e] : 1;
    set_weights(f);
}

/* The variance of each column around the current curve. */
static void columns_now(const PeFit *f, f64 *var) {
    for (int e = 0; e < PE_MAX_EQUATIONS; e++) var[e] = 0;
    for (int i = 0; i < f->m; i++) var[f->own.obs_eq[i]] += f->r[i] * f->r[i];
    for (int e = 0; e < PE_MAX_EQUATIONS; e++) var[e] = f->count[e] > 0 ? f->var[e] * (var[e] / f->count[e]) : 0;
}

/* What the fit makes small, to compare starts: the sum of squares, or for weights by column the
 * geometric mean of the variances, which is least where the likelihood is greatest. */
static f64 badness(const PeFit *f) {
    if (!f->base || !isfinite(f->sse)) return f->sse;
    f64 var[PE_MAX_EQUATIONS], sum = 0, n = 0;
    columns_now(f, var);
    for (int e = 0; e < PE_MAX_EQUATIONS; e++)
        if (f->count[e] > 0) sum += f->count[e] * log(var[e]), n += f->count[e];
    return exp(sum / n);
}

/* The parameters have settled for these weights. Are the weights right for the parameters too? If
 * not, takes better ones. A column that the curve goes through would get an endless weight. */
typedef enum { STEADY, CHANGED, PERFECT } Columns;
static Columns reweigh(PeFit *f) {
    f64 var[PE_MAX_EQUATIONS], size[PE_MAX_EQUATIONS] = {0}, change = 0;
    int perfect = -1, columns = 0, exact = 0;
    columns_now(f, var);
    for (int i = 0; i < f->m; i++) size[f->own.obs_eq[i]] += f->base[i] * pow(f->own.obs_y[i], 2);
    for (int e = 0; e < PE_MAX_EQUATIONS; e++) {
        if (!(f->count[e] > 0)) continue;
        columns++;
        if (var[e] <= 1e-20 * size[e] / f->count[e]) exact++, perfect = e;
        change = fmax(change, fabs(var[e] / f->var[e] - 1));
    }
    if (exact == columns) return STEADY; /* data without any scatter */
    if (exact) {
        for (int i = f->m - 1; i >= 0; i--)
            if (f->own.obs_eq[i] == perfect) f->bad_obs = i;
        return PERFECT;
    }
    if (change <= 1e-8) return STEADY;
    memcpy(f->var, var, sizeof var);
    set_weights(f);
    return CHANGED;
}

PeFit *pe_fit_begin(const PeProblem *p, const f64 *start, const f64 *lo, const f64 *hi, const PeFitOptions *o,
                    PeDiags *d) {
    const int n = pe_problem_nfree(p), m = p->s->nobs;
    const int starts = o ? CLAMP(o->starts, 1, MAX_STARTS) : 1;
    if (!acceptable(p, n, start, lo, hi, starts, d)) return NULL;

    PeFit *f = calloc(1, sizeof *f);
    const size_t N = (size_t)n, M = (size_t)m;
    const size_t need = 8 * N + (size_t)(starts - 1) * N + 2 * M * N + 2 * M + (M + N) * N + (M + N) + pe_predict_work(p) + M;
    if (f) f->block = malloc(need * sizeof *f->block);
    if (!f || !f->block) {
        free(f);
        pe_diag_add(d, 0, 0, 0, "There is not enough memory for this fit.");
        return NULL;
    }
    f64 *at = f->block, *weights;
    f64 **const parts[] = {&f->x, &f->trial, &f->best, &f->lo, &f->hi, &f->g, &f->scale, &f->delta, &f->seeds,
                           &f->J, &f->Jt, &f->r, &f->rt, &f->A, &f->b, &f->work, &weights};
    const size_t sizes[] = {N, N, N, N, N, N, N, N, (size_t)(starts - 1) * N,
                            M * N, M * N, M, M, (M + N) * N, M + N, pe_predict_work(p), M};
    for (int i = 0; i < ARRAY_LEN(sizes); i++) {
        *parts[i] = at;
        at += sizes[i];
    }
    f->p = *p;
    f->n = n;
    f->m = m;
    f->starts = starts;
    f->max_iter = o && o->max_iter > 0 ? o->max_iter : p->m->by_column ? 5 * DEFAULT_ITERATIONS : DEFAULT_ITERATIONS;
    f->bad_obs = -1;
    f->sse = INFINITY;
    if (p->m->by_column) begin_columns(f, p->s, weights);
    else f->data = data_length(p);
    for (int i = 0; i < n; i++) {
        f->x[i] = f->best[i] = start[i];
        f->lo[i] = lo ? lo[i] : -INFINITY;
        f->hi[i] = hi ? hi[i] : INFINITY;
    }
    if (starts > 1) spread_starts(f, o->seed);
    return f;
}

/* Weighted residuals and Jacobian at x. Returns the sum of squares, infinite outside the domain. */
static f64 evaluate(PeFit *f, const f64 *x, f64 *J, f64 *r, int *bad) {
    if (!pe_predict(&f->p, x, r, J, f->work, bad)) return INFINITY;
    f64 sse = 0, worst = -1;
    int worst_obs = 0;
    for (int i = 0; i < f->m; i++) {
        const f64 w = sqrt(f->p.s->obs_w[i]);
        f64 slope;
        r[i] = w * pe_lik_residual(f->p.m->objective, f->p.s->obs_y[i], r[i], &slope);
        if (isnan(r[i])) { /* a prediction that this distribution does not allow */
            *bad = i;
            return INFINITY;
        }
        for (int j = 0; j < f->n; j++) J[i * f->n + j] *= w * slope;
        sse += r[i] * r[i];
        if (fabs(r[i]) > worst) worst = fabs(r[i]), worst_obs = i;
    }
    if (!isfinite(sse)) *bad = worst_obs;
    return isfinite(sse) ? sse : INFINITY;
}

/* The current start has ended: keep it if it is the best, then move on. */
static void end_start(PeFit *f, PeFitStatus st) {
    if (st == PE_FIT_CONVERGED && f->base) {
        const Columns c = reweigh(f);
        if (c == CHANGED && f->iter < f->max_iter) {
            f->again = true;
            f->placed = false;
            return;
        }
        if (c == CHANGED) st = PE_FIT_MAX_ITER;
        if (c == PERFECT) f->no_scatter = true, st = PE_FIT_DOMAIN;
    }
    if (st == PE_FIT_CONVERGED) {
        f64 norm[PE_MAX_PARAMS], s[PE_MAX_PARAMS], V[PE_MAX_PARAMS * PE_MAX_PARAMS];
        int bad;
        if (!pe_predict(&f->p, f->x, f->rt, f->Jt, f->work, &bad) || pe_scaled_svd(&f->p, f->x, f->rt, f->Jt, norm, s, V) < f->n)
            st = PE_FIT_RANK_DEFICIENT;
    }
    if (st != PE_FIT_DOMAIN) {
        const f64 bad = badness(f);
        const bool lower = !f->have_best || bad < f->best_bad * (1 - 1e-9);
        const bool surer = f->have_best && st == PE_FIT_CONVERGED && f->best_status != PE_FIT_CONVERGED &&
                           bad <= f->best_bad * (1 + 1e-9);
        if (lower || surer) {
            f->have_best = true;
            f->best_sse = f->sse;
            f->best_bad = bad;
            memcpy(f->best_var, f->var, sizeof f->var);
            f->best_status = st;
            memcpy(f->best, f->x, (size_t)f->n * sizeof *f->x);
        }
    }
    f->start++;
    f->placed = false;
    f->sse = INFINITY;
    if (f->start < f->starts) memcpy(f->x, f->seeds + (f->start - 1) * f->n, (size_t)f->n * sizeof *f->x);
    else f->status = f->have_best ? f->best_status : f->no_scatter ? PE_FIT_NO_SCATTER : PE_FIT_DOMAIN;
}

static bool held(const PeFit *f, int j) { /* at a bound that the fit pushes against */
    return (f->x[j] >= f->hi[j] && f->g[j] >= 0) || (f->x[j] <= f->lo[j] && f->g[j] <= 0);
}

/* Take in a newly accepted point. True when it already is the answer. */
static bool arrive(PeFit *f) {
    const f64 len = sqrt(f->sse);
    f->slope = 0;
    for (int j = 0; j < f->n; j++) {
        f64 g = 0;
        for (int i = 0; i < f->m; i++) g += f->J[i * f->n + j] * f->r[i];
        f->g[j] = g;
        const f64 col = column_length(f->J, f->m, f->n, j);
        f->scale[j] = fmax(f->scale[j], col);
        if (!held(f, j) && col > 0 && len > 0) f->slope = fmax(f->slope, fabs(g) / col / len);
    }
    return f->slope <= 1e-10 || len <= 16 * DBL_EPSILON * f->data;
}

static void place(PeFit *f) {
    int bad = -1;
    f->placed = true;
    if (f->again) f->iter++, f->total_iter++;
    else f->iter = 0;
    f->again = false;
    f->lambda = 1e-3;
    f->grow = 2;
    memset(f->scale, 0, (size_t)f->n * sizeof *f->scale);
    f->sse = evaluate(f, f->x, f->J, f->r, &bad);
    if (!isfinite(f->sse)) {
        if (f->start == 0) f->bad_obs = bad;
        end_start(f, PE_FIT_DOMAIN);
    } else if (arrive(f)) {
        end_start(f, PE_FIT_CONVERGED);
    }
}

static f64 scale_of(const PeFit *f, int j) { return f->scale[j] > 0 ? f->scale[j] : 1; }

/* Solve for a damped step over the parameters that may move. Fills delta and trial. */
static bool propose(PeFit *f) {
    int move[PE_MAX_PARAMS], k = 0;
    for (int j = 0; j < f->n; j++)
        if (!held(f, j)) move[k++] = j;
    memcpy(f->trial, f->x, (size_t)f->n * sizeof *f->x);
    memset(f->delta, 0, (size_t)f->n * sizeof *f->delta);
    if (!k) return true;
    memset(f->A, 0, (size_t)(f->m + k) * (size_t)k * sizeof *f->A);
    memset(f->b, 0, (size_t)(f->m + k) * sizeof *f->b);
    for (int i = 0; i < f->m; i++) {
        for (int c = 0; c < k; c++) f->A[i * k + c] = f->J[i * f->n + move[c]] / scale_of(f, move[c]);
        f->b[i] = f->r[i];
    }
    for (int c = 0; c < k; c++) f->A[(f->m + c) * k + c] = sqrt(f->lambda);
    f64 step[PE_MAX_PARAMS];
    if (!pe_qr_solve(f->A, f->m + k, k, f->b, step)) return false;
    for (int c = 0; c < k; c++) {
        const int j = move[c];
        f->trial[j] = fmin(f->hi[j], fmax(f->lo[j], f->x[j] + step[c] / scale_of(f, j)));
        f->delta[j] = f->trial[j] - f->x[j];
        if (!isfinite(f->delta[j])) return false;
    }
    return true;
}

static void swap(f64 **a, f64 **b) {
    f64 *t = *a;
    *a = *b;
    *b = t;
}

/* Tiny steps alone prove nothing: heavy damping makes every step tiny. An answer is also flat, or
 * fits the data to within rounding. */
static bool flat(const PeFit *f) { return f->slope <= 1e-6 || sqrt(f->sse) <= 1e-10 * f->data; }

static void try_step(PeFit *f) {
    f->iter++;
    f->total_iter++;
    const bool solved = propose(f);
    f64 predicted = 0, actual = -INFINITY, step = 0, size = 0, sse = INFINITY;
    if (solved) {
        for (int i = 0; i < f->m; i++) {
            f64 t = 0;
            for (int j = 0; j < f->n; j++) t += f->J[i * f->n + j] * f->delta[j];
            predicted += t * (2 * f->r[i] - t);
        }
        for (int j = 0; j < f->n; j++) {
            step = hypot(step, scale_of(f, j) * f->delta[j]);
            size = hypot(size, scale_of(f, j) * f->x[j]);
        }
        int bad;
        if (predicted > 0) sse = evaluate(f, f->trial, f->Jt, f->rt, &bad);
        if (isfinite(sse)) {
            actual = 0;
            for (int i = 0; i < f->m; i++) actual += (f->r[i] - f->rt[i]) * (f->r[i] + f->rt[i]);
        }
    }
    const bool settled = solved && step <= 1e-12 * size && predicted <= 1e-12 * f->sse && fabs(actual) <= 1e-12 * f->sse;
    const f64 gain = predicted > 0 ? actual / predicted : -1;
    if (gain > 1e-4) {
        swap(&f->x, &f->trial);
        swap(&f->J, &f->Jt);
        swap(&f->r, &f->rt);
        f->sse = sse;
        const f64 q = 2 * gain - 1;
        f->lambda = fmax(1e-16, f->lambda * fmax(1.0 / 3, 1 - q * q * q));
        f->grow = 2;
        if (arrive(f) || (settled && flat(f))) {
            end_start(f, PE_FIT_CONVERGED);
            return;
        }
    } else {
        const bool stuck = (solved && step <= DBL_EPSILON * size) || f->lambda > 1e30;
        if (settled && flat(f)) {
            end_start(f, PE_FIT_CONVERGED);
            return;
        }
        if (stuck) { /* rounding allows no smaller step */
            end_start(f, flat(f) ? PE_FIT_CONVERGED : PE_FIT_NO_PROGRESS);
            return;
        }
        f->lambda *= f->grow;
        f->grow *= 2;
    }
    if (f->iter >= f->max_iter) end_start(f, PE_FIT_MAX_ITER);
}

PeFitStatus pe_fit_step(PeFit *f, int iterations) {
    while (f->status == PE_FIT_RUNNING && iterations > 0) {
        if (!f->placed) {
            if (f->again) iterations--;
            place(f);
        } else {
            try_step(f);
            iterations--;
        }
    }
    return f->status;
}

void pe_fit_cancel(PeFit *f) {
    if (f->status == PE_FIT_RUNNING) f->status = PE_FIT_CANCELLED;
}

/* While a later start is running, the best finished one may still be better. */
static bool current_is_best(const PeFit *f) { return !f->have_best || badness(f) < f->best_bad; }

PeFitStatus pe_fit_status(const PeFit *f) { return f->status; }
const f64 *pe_fit_params(const PeFit *f) { return current_is_best(f) && f->start < f->starts ? f->x : f->best; }
f64 pe_fit_sse(const PeFit *f) { return current_is_best(f) ? f->sse : f->best_sse; }
void pe_fit_weights(const PeFit *f, f64 *out) {
    const PeDataset *s = f->p.s;
    const f64 *var = current_is_best(f) && f->start < f->starts ? f->var : f->best_var;
    for (int i = 0; i < f->m; i++) out[i] = f->base ? f->base[i] / var[s->obs_eq[i]] : s->obs_w[i];
}
int pe_fit_iterations(const PeFit *f) { return f->total_iter; }
int pe_fit_bad_obs(const PeFit *f) { return f->bad_obs; }

void pe_fit_free(PeFit *f) {
    if (!f) return;
    free(f->block);
    free(f);
}
