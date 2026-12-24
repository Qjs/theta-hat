#include "core/stats.h"
#include "core/likelihood.h"
#include "core/linalg.h"
#include "q_util.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N = PE_MAX_PARAMS };

/* ---- Student's t ------------------------------------------------------------ */

/* Continued fraction for the incomplete beta function (modified Lentz). */
static f64 beta_fraction(f64 a, f64 b, f64 x) {
    const f64 tiny = 1e-300;
    f64 c = 1, d = 1 - (a + b) * x / (a + 1);
    d = 1 / (fabs(d) < tiny ? tiny : d);
    f64 h = d;
    for (int m = 1; m < 100000; m++) {
        f64 k = m * (b - m) * x / ((a + 2 * m - 1) * (a + 2 * m));
        d = 1 + k * d;
        c = 1 + k / c;
        d = 1 / (fabs(d) < tiny ? tiny : d);
        if (fabs(c) < tiny) c = tiny;
        h *= d * c;
        k = -(a + m) * (a + b + m) * x / ((a + 2 * m) * (a + 2 * m + 1));
        d = 1 + k * d;
        c = 1 + k / c;
        d = 1 / (fabs(d) < tiny ? tiny : d);
        if (fabs(c) < tiny) c = tiny;
        h *= d * c;
        if (fabs(d * c - 1) < 4 * DBL_EPSILON) break;
    }
    return h;
}

/* Probability above t, for t >= 0. */
static f64 t_tail(f64 t, f64 df) {
    const f64 a = df / 2, b = 0.5, x = df / (df + t * t), y = t * t / (df + t * t);
    if (y == 0) return 0.5;
    const f64 front = exp(lgamma(a + b) - lgamma(a) - lgamma(b) + a * log(x) + b * log(y));
    if (x < (a + 1) / (a + b + 2)) return 0.5 * front * beta_fraction(a, b, x) / a;
    return 0.5 * (1 - front * beta_fraction(b, a, y) / b);
}

f64 pe_t_quantile(f64 p, f64 df) {
    if (!(p > 0 && p < 1 && df > 0)) return NAN;
    if (p == 0.5) return 0;
    const f64 tail = p < 0.5 ? p : 1 - p;
    f64 lo = 0, hi = 1;
    while (t_tail(hi, df) > tail && hi < 1e300) lo = hi, hi *= 2;
    for (int i = 0; i < 200 && hi - lo > 2 * DBL_EPSILON * hi; i++) {
        const f64 mid = lo + (hi - lo) / 2;
        if (t_tail(mid, df) > tail) lo = mid;
        else hi = mid;
    }
    return p < 0.5 ? -hi : hi;
}

/* ---- intervals -------------------------------------------------------------- */

void pe_stats_free(PeStats *s) {
    free(s->se); /* the start of one block */
    memset(s, 0, sizeof *s);
}

/* "a", "a and b" or "a, b and c", shortened when long. */
static void join_names(const PeProblem *p, const bool *in, int n, char *out, size_t cap) {
    int left = 0;
    for (int i = 0; i < n; i++) left += in[i];
    out[0] = 0;
    for (int i = 0, k = 0; i < n; i++) {
        if (!in[i]) continue;
        char name[2 * N + 4];
        pe_problem_free_name(p, i, name, sizeof name);
        const size_t len = strlen(out);
        if (len + strlen(name) + 20 > cap) {
            snprintf(out + len, cap - len, " and %d more", left);
            return;
        }
        snprintf(out + len, cap - len, "%s%s", k == 0 ? "" : left == 1 ? " and " : ", ", name);
        left--;
        k++;
    }
}

static void explain_rank(const PeProblem *p, int n, int rank, const f64 *norm, const f64 *V, PeStats *out, PeDiags *w) {
    bool idle[N] = {false}, mixed[N] = {false};
    int nidle = 0, nmixed = 0;
    for (int j = 0; j < n; j++) nidle += idle[j] = norm[j] == 0;
    for (int k = rank; k < n; k++)
        for (int j = 0; j < n; j++) mixed[j] = mixed[j] || (!idle[j] && fabs(V[j * n + k]) > 0.1);
    for (int j = 0; j < n; j++) nmixed += mixed[j];
    char names[110];
    if (nidle) {
        join_names(p, idle, n, names, sizeof names);
        snprintf(out->why_not, sizeof out->why_not, "%s %s no effect on the predictions at these values, so the fit cannot improve %s. Try other start values, not 0. "
                 "If that does not help, this data cannot determine %s.",
                 names, nidle == 1 ? "has" : "have", nidle == 1 ? "it" : "them", nidle == 1 ? "it" : "them");
        pe_diag_add(w, 0, 0, 0, "%s", out->why_not);
    }
    if (nmixed) {
        join_names(p, mixed, n, names, sizeof names);
        if (nmixed == 1) snprintf(out->why_not, sizeof out->why_not, "This data cannot determine %s.", names);
        else
            snprintf(out->why_not, sizeof out->why_not,
                     "This data cannot tell %s apart: other values fit just as well. Fix one, or add data.", names);
        pe_diag_add(w, 0, 0, 0, "%s", out->why_not);
    }
}

/* An input that changes by less than 1% of its size. */
static bool narrow(f64 lo, f64 hi) { return lo < hi && hi - lo < 0.01 * fmax(fabs(lo), fabs(hi)); }

/* What the inputs look like, as far as it explains why parameters are poorly determined. */
static void explain_inputs(const PeProblem *p, PeDiags *w) {
    const PeModel *m = p->m;
    const PeDataset *d = p->s;
    const bool per_run = pe_problem_nfree(p) > m->nparam;
    bool fixed[PE_MAX_INPUTS], steady[PE_MAX_INPUTS];
    f64 mean[PE_MAX_INPUTS], spread[PE_MAX_INPUTS];
    for (int k = 0; k < m->ninput; k++) {
        const char *name = pe_input_name(m, k);
        f64 lo = INFINITY, hi = -INFINITY, first[2] = {NAN, NAN};
        steady[k] = true;
        mean[k] = 0;
        for (int i = 0; i < d->nobs; i++) {
            const f64 v = d->in[d->obs_row[i] * m->ninput + k];
            lo = fmin(lo, v), hi = fmax(hi, v);
            mean[k] += (v - mean[k]) / (i + 1);
        }
        for (int r = 0; r < d->nrun; r++) {
            first[0] = NAN;
            for (int i = 0; i < d->nobs; i++) {
                if (d->row_run[d->obs_row[i]] != r) continue;
                first[1] = d->in[d->obs_row[i] * m->ninput + k];
                if (isnan(first[0])) first[0] = first[1];
                steady[k] = steady[k] && first[0] == first[1];
            }
        }
        spread[k] = 0;
        for (int i = 0; i < d->nobs; i++) spread[k] = hypot(spread[k], d->in[d->obs_row[i] * m->ninput + k] - mean[k]);
        fixed[k] = lo == hi;
        if (fixed[k])
            pe_diag_add(w, 0, 0, 0, "%s is %.6g in every row, so this data cannot show its effect. Add data at other values of %s.", name, lo, name);
        else if (narrow(lo, hi))
            pe_diag_add(w, 0, 0, 0, "%s only runs from %.6g to %.6g, so its effect is hard to see. Add data over a wider range of %s.", name, lo, hi, name);
        else if (per_run && steady[k])
            pe_diag_add(w, 0, 0, 0, "%s does not change within a run, so its effect can hide in the parameters with one value per run.", name);
    }
    for (int a = 0; a < m->ninput; a++)
        for (int b = a + 1; b < m->ninput; b++) {
            if (fixed[a] || fixed[b]) continue;
            f64 r = 0;
            for (int i = 0; i < d->nobs; i++) {
                const f64 *in = d->in + d->obs_row[i] * m->ninput;
                r += (in[a] - mean[a]) / spread[a] * ((in[b] - mean[b]) / spread[b]);
            }
            if (fabs(r) > 0.999)
                pe_diag_add(w, 0, 0, 0, "%s and %s change in step, so their effects are hard to tell apart. Add data where only one of them changes.",
                            pe_input_name(m, a), pe_input_name(m, b));
        }
}

static bool any_narrow(const PeProblem *p) {
    for (int k = 0; k < p->m->ninput; k++) {
        f64 lo = INFINITY, hi = -INFINITY;
        for (int i = 0; i < p->s->nobs; i++) {
            const f64 v = p->s->in[p->s->obs_row[i] * p->m->ninput + k];
            lo = fmin(lo, v), hi = fmax(hi, v);
        }
        if (narrow(lo, hi)) return true;
    }
    return false;
}

/* Names parameters whose interval is wide beside their size and for which the data are to blame.
 * grown: how many times larger each standard error is than if the others were known. Its square is
 * the variance inflation factor, and above 10 is the usual sign of trouble. An estimate near 0 is
 * wide beside its size as well, without any fault of the data, so width alone is not enough. */
static bool explain_weak(const PeProblem *p, int n, const f64 *x, const f64 *grown, const f64 *half, PeDiags *w) {
    bool weak[N] = {false}, traded = false;
    const bool flat = any_narrow(p);
    int count = 0;
    for (int j = 0; j < n; j++) {
        const bool trades = grown[j] * grown[j] > 10;
        weak[j] = half[j] > 0.5 * fabs(x[j]) && (trades || flat);
        count += weak[j];
        traded = traded || (weak[j] && trades);
    }
    if (!count) return false;
    char names[90];
    join_names(p, weak, n, names, sizeof names);
    pe_diag_add(w, 0, 0, 0, "This data determines %s only weakly%s. Add data over a wider range, or fix a value you know.", names,
                !traded ? "" : count == 1 ? ": other parameters can make up for a change in it" : ": a change in one can be made up by the others");
    return true;
}

/* Least squares counts every column alike, so one that scatters far more than another decides the fit. */
static void explain_columns(const PeProblem *p, const f64 *yhat, PeDiags *w) {
    const PeModel *m = p->m;
    const PeDataset *d = p->s;
    if (pe_objective_relative(m->objective)) return;
    int least = -1, most = -1;
    f64 rms[PE_MAX_EQUATIONS];
    for (int e = 0; e < m->neq; e++) {
        int n = 0;
        rms[e] = 0;
        for (int i = 0; i < d->nobs; i++)
            if (d->obs_eq[i] == e) rms[e] = hypot(rms[e], (d->obs_y[i] - yhat[i]) * sqrt(d->obs_w[i])), n++;
        if (n < 3) continue;
        rms[e] /= sqrt(n);
        if (least < 0 || rms[e] < rms[least]) least = e;
        if (most < 0 || rms[e] > rms[most]) most = e;
    }
    if (least < 0 || !(rms[most] > 10 * rms[least])) return;
    const char *big = pe_equation_name(m, most), *small = pe_equation_name(m, least);
    const char *advice = m->weight_column < 0 ? " To weight each column by its own scatter, use objective least_squares weights by_column." : "";
    if (rms[least] > 0)
        pe_diag_add(w, 0, 0, 0, "%.24s scatters about %.2g times as much as %.24s, so %.24s hardly counts in this fit.%s", big, rms[most] / rms[least], small, small, advice);
}

static bool build(const PeProblem *p, const f64 *x, const f64 *lo, const f64 *hi, f64 sse, f64 level, PeDiags *columns, PeStats *out, PeDiags *w) {
    memset(out, 0, sizeof *out);
    const int n = pe_problem_nfree(p), m = p->s->nobs;
    out->nfree = n;
    out->nobs = m;
    out->s2 = out->cond = NAN;
    out->loglik = out->aicc = out->scatter = out->scatter_se = out->scatter_lo = out->scatter_hi = NAN;
    out->nlik = n + (p->m->by_column ? p->m->noutput : 1);
    if (n < 1 || n > N) {
        pe_diag_add(w, 0, 0, 0, "There are no parameters to report on.");
        return false;
    }
    f64 norm[N], s[N], V[N * N];
    f64 *jac = malloc(((size_t)m * (size_t)(n + 1) + pe_predict_work(p)) * sizeof *jac);
    if (!jac) {
        pe_diag_add(w, 0, 0, 0, "There is not enough memory to work out intervals.");
        return false;
    }
    f64 *yhat = jac + (size_t)m * (size_t)n, *work = yhat + m;
    const bool ok = pe_predict(p, x, yhat, jac, work, NULL);
    if (ok) out->rank = pe_scaled_svd(p, x, yhat, jac, norm, s, V);
    f64 size = 0; /* of the data, on the scale of the residuals */
    for (int i = 0; i < m; i++) size = hypot(size, pe_objective_relative(p->m->objective) ? 1 : p->s->obs_y[i] * sqrt(p->s->obs_w[i]));
    if (ok && columns && sqrt(sse) > 1e-10 * size) explain_columns(p, yhat, columns);
    free(jac);
    if (!ok) {
        pe_diag_add(w, 0, 0, 0, "The model has no finite value at these estimates.");
        return false;
    }
    out->df = m - out->rank;
    const PeObjective o = p->m->objective;
    if (out->df > 0) out->s2 = o == PE_GAMMA ? 1 / pe_lik_scatter(o, sse / out->df) : sse / out->df;
    if (sqrt(sse) > 1e-10 * size) {
        out->loglik = pe_lik_log(o, sse, p->s->obs_y, p->s->obs_w, m);
        out->aicc = pe_aicc(out->loglik, out->nlik, m);
    }
    out->cond = out->rank < n ? INFINITY : s[0] / s[n - 1];

    if (out->rank < n) {
        explain_rank(p, n, out->rank, norm, V, out, w);
        explain_inputs(p, w);
        return true;
    }
    if (!(out->df > 0)) {
        snprintf(out->why_not, sizeof out->why_not,
                 "There are as many parameters as measurements, so nothing is left to judge the scatter from.");
        return true;
    }
    for (int j = 0; j < n; j++) {
        const bool low = lo && x[j] <= lo[j], high = hi && x[j] >= hi[j];
        if (!low && !high) continue;
        char name[2 * N + 4];
        pe_problem_free_name(p, j, name, sizeof name);
        snprintf(out->why_not, sizeof out->why_not, "%s is at its %s bound, so its uncertainty cannot be estimated this way.",
                 name, low ? "lower" : "upper");
        return true;
    }

    f64 *block = malloc((size_t)(3 * n + 2 * n * n) * sizeof *block);
    if (!block) {
        pe_diag_add(w, 0, 0, 0, "There is not enough memory to work out intervals.");
        return false;
    }
    out->se = block;
    out->lo = block + n;
    out->hi = block + 2 * n;
    out->cov = block + 3 * n;
    out->corr = out->cov + n * n;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            f64 sum = 0;
            for (int k = 0; k < n; k++) sum += V[i * n + k] / s[k] * (V[j * n + k] / s[k]);
            out->cov[i * n + j] = out->s2 * (sum / norm[i] / norm[j]);
            out->corr[i * n + j] = sum; /* scaled below */
        }
    f64 root[N];
    for (int i = 0; i < n; i++) root[i] = sqrt(out->corr[i * n + i]);
    f64 half[N];
    const f64 t = pe_t_quantile(0.5 + level / 2, out->df);
    int a = 0, b = 0;
    f64 most = -1;
    for (int i = 0; i < n; i++) {
        out->se[i] = sqrt(out->s2) * root[i] / norm[i];
        half[i] = t * out->se[i];
        out->lo[i] = x[i] - half[i];
        out->hi[i] = x[i] + t * out->se[i];
        for (int j = 0; j < n; j++) {
            f64 *c = &out->corr[i * n + j];
            *c = i == j ? 1 : *c / (root[i] * root[j]);
            if (j > i && fabs(*c) > most) most = fabs(*c), a = i, b = j;
        }
    }
    out->intervals_ok = true;
    if (sse > 0) {
        /* The sum of squares over the variance is chi-square for the normal and the lognormal, and
         * close to it for the gamma. Its limits give those of the scatter. */
        const f64 one = pe_lik_scatter(o, sse / (2 * pe_gamma_quantile(0.5 + level / 2, out->df / 2)));
        const f64 two = pe_lik_scatter(o, sse / (2 * pe_gamma_quantile(0.5 - level / 2, out->df / 2)));
        const f64 k = out->scatter = pe_lik_scatter(o, sse / m);
        out->scatter_lo = fmin(one, two);
        out->scatter_hi = fmax(one, two);
        if (o == PE_GAMMA) out->scatter_se = 1 / sqrt(m * (k > 1e6 ? 1 / (2 * k * k) : pe_trigamma(k) - 1 / k));
        else out->scatter_se = k / sqrt(2.0 * m);
    }
    if (out->cond > 1e6 && n > 1) {
        bool pair[N] = {false};
        char names[110];
        pair[a] = pair[b] = true;
        join_names(p, pair, n, names, sizeof names);
        pe_diag_add(w, 0, 0, 0, "This data can barely tell %s apart, so treat their values and intervals with care.", names);
        explain_inputs(p, w);
    } else if (explain_weak(p, n, x, root, half, w)) explain_inputs(p, w);
    return true;
}

bool pe_stats_build(const PeProblem *p, const f64 *x, const f64 *lo, const f64 *hi, f64 sse, f64 level, PeStats *out, PeDiags *w) {
    PeDiags columns; /* comes last: what the data cannot determine matters more */
    pe_diag_clear(&columns);
    const bool ok = build(p, x, lo, hi, sse, level, &columns, out, w);
    if (ok && columns.n) pe_diag_add(w, 0, 0, 0, "%s", columns.items[0].msg);
    return ok;
}

void pe_stats_doubt(const PeProblem *p, const f64 *x, f64 sse, f64 level, PeDiags *w) {
    PeStats s;
    if (build(p, x, NULL, NULL, sse, level, NULL, &s, w)) pe_stats_free(&s);
}

f64 pe_column_weight(const PeProblem *p, int eq) {
    const PeDataset *d = p->s;
    for (int i = 0; i < d->nobs && p->m->by_column; i++)
        if (d->obs_eq[i] == eq) return d->obs_w[i];
    return 1;
}

f64 pe_column_sd(const PeProblem *p, const PeStats *s, int eq) { return sqrt(s->s2 / pe_column_weight(p, eq)); }

/* ---- curves ----------------------------------------------------------------- */

bool pe_band(const PeProblem *p, const f64 *free_values, const PeStats *s, f64 level, const PeBandRequest *r, f64 *x,
             f64 *y, f64 *ci, f64 *pi, f64 *sens) {
    const PeModel *m = p->m;
    if (r->eq < 0 || r->eq >= m->neq || r->n < 1 || r->run < 0 || r->run >= p->s->nrun || r->input < -1 ||
        r->input >= m->ninput)
        return false;
    const int n = pe_problem_nfree(p);
    if (n > N) return false;
    f64 *in = malloc(pe_predict_work(p) * sizeof *in);
    if (!in) return false;
    f64 *out = in + p->t->nin, *reg = out + p->t->nout;
    int index[N] = {0};
    for (int k = 0; k < m->nparam; k++) {
        index[k] = pe_problem_free_index(p, k, r->run);
        in[m->ninput + k] = free_values[index[k]];
    }
    if (m->ninput) memcpy(in, r->held, (size_t)m->ninput * sizeof *in);
    const bool bands = (ci || pi) && s && s->intervals_ok;
    const bool measured = m->sym[m->eq_sym[r->eq]].is_output;
    const f64 t = bands ? pe_t_quantile(0.5 + level / 2, s->df) : NAN;
    const f64 *row = out + r->eq * (1 + m->nparam);
    const f64 s2 = bands ? s->s2 / pe_column_weight(p, r->eq) : 0;
    if (sens) memset(sens, 0, (size_t)r->n * (size_t)n * sizeof *sens);

    for (int i = 0; i < r->n; i++) {
        const f64 at = r->n == 1 ? r->from : r->from + (r->to - r->from) * i / (r->n - 1);
        if (x) x[i] = at;
        if (r->input >= 0) in[r->input] = at;
        pe_tape_eval(p->t, in, out, reg);
        if (y) y[i] = isfinite(row[0]) ? row[0] : NAN;
        f64 var = bands && isfinite(row[0]) ? 0 : NAN;
        for (int a = 0; a < m->nparam; a++) {
            if (sens) sens[i * n + index[a]] = isfinite(row[1 + a]) ? row[1 + a] * free_values[index[a]] : NAN;
            for (int b = 0; b < m->nparam && bands; b++) var += row[1 + a] * row[1 + b] * s->cov[index[a] * n + index[b]];
        }
        if (var < 0) var = 0; /* rounding */
        if (!isfinite(var)) var = NAN;
        for (int side = 0; side < 2; side++) {
            const f64 far = side ? t : -t, at_y = row[0];
            f64 curve = at_y + far * sqrt(var), one = at_y + far * sqrt(var + s2);
            if (measured && pe_objective_relative(m->objective)) { /* on the scale of log(y), so both stay above 0 */
                const f64 v = at_y > 0 ? var / (at_y * at_y) : NAN;
                curve = at_y * exp(far * sqrt(v));
                one = at_y * exp(far * sqrt(v + s2));
                if (m->objective == PE_GAMMA && bands && isfinite(v)) /* a wider gamma, with a tail for few data */
                    one = pe_lik_quantile(PE_GAMMA, 0.5 * erfc(-far / sqrt(2)), at_y, 1 / (v + s2));
            }
            if (ci) ci[2 * i + side] = curve;
            if (pi) pi[2 * i + side] = measured && bands ? one : NAN;
        }
    }
    free(in);
    return true;
}
