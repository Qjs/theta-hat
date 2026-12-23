#include "core/stats.h"
#include "core/linalg.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N = PE_MAX_PARAMS };

/* ---- Student's t ------------------------------------------------------------ */

/* Continued fraction for the incomplete beta function (modified Lentz). */
static double beta_fraction(double a, double b, double x) {
    const double tiny = 1e-300;
    double c = 1, d = 1 - (a + b) * x / (a + 1);
    d = 1 / (fabs(d) < tiny ? tiny : d);
    double h = d;
    for (int m = 1; m < 100000; m++) {
        double k = m * (b - m) * x / ((a + 2 * m - 1) * (a + 2 * m));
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
static double t_tail(double t, double df) {
    const double a = df / 2, b = 0.5, x = df / (df + t * t), y = t * t / (df + t * t);
    if (y == 0) return 0.5;
    const double front = exp(lgamma(a + b) - lgamma(a) - lgamma(b) + a * log(x) + b * log(y));
    if (x < (a + 1) / (a + b + 2)) return 0.5 * front * beta_fraction(a, b, x) / a;
    return 0.5 * (1 - front * beta_fraction(b, a, y) / b);
}

double pe_t_quantile(double p, double df) {
    if (!(p > 0 && p < 1 && df > 0)) return NAN;
    if (p == 0.5) return 0;
    const double tail = p < 0.5 ? p : 1 - p;
    double lo = 0, hi = 1;
    while (t_tail(hi, df) > tail && hi < 1e300) lo = hi, hi *= 2;
    for (int i = 0; i < 200 && hi - lo > 2 * DBL_EPSILON * hi; i++) {
        const double mid = lo + (hi - lo) / 2;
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

static void explain_rank(const PeProblem *p, int n, int rank, const double *norm, const double *V, PeStats *out, PeDiags *w) {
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

bool pe_stats_build(const PeProblem *p, const double *x, const double *lo, const double *hi, double sse, double level,
                    PeStats *out, PeDiags *w) {
    memset(out, 0, sizeof *out);
    const int n = pe_problem_nfree(p), m = p->s->nobs;
    out->nfree = n;
    out->nobs = m;
    out->s2 = out->cond = NAN;
    if (n < 1 || n > N) {
        pe_diag_add(w, 0, 0, 0, "There are no parameters to report on.");
        return false;
    }
    double norm[N], s[N], V[N * N];
    double *jac = malloc(((size_t)m * (size_t)(n + 1) + pe_predict_work(p)) * sizeof *jac);
    if (!jac) {
        pe_diag_add(w, 0, 0, 0, "There is not enough memory to work out intervals.");
        return false;
    }
    double *yhat = jac + (size_t)m * (size_t)n, *work = yhat + m;
    const bool ok = pe_predict(p, x, yhat, jac, work, NULL);
    if (ok) out->rank = pe_scaled_svd(p, x, jac, norm, s, V);
    free(jac);
    if (!ok) {
        pe_diag_add(w, 0, 0, 0, "The model has no finite value at these estimates.");
        return false;
    }
    out->df = m - out->rank;
    if (out->df > 0) out->s2 = sse / out->df;
    out->cond = out->rank < n ? INFINITY : s[0] / s[n - 1];

    if (out->rank < n) {
        explain_rank(p, n, out->rank, norm, V, out, w);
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

    double *block = malloc((size_t)(3 * n + 2 * n * n) * sizeof *block);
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
            double sum = 0;
            for (int k = 0; k < n; k++) sum += V[i * n + k] / s[k] * (V[j * n + k] / s[k]);
            out->cov[i * n + j] = out->s2 * (sum / norm[i] / norm[j]);
            out->corr[i * n + j] = sum; /* scaled below */
        }
    double root[N];
    for (int i = 0; i < n; i++) root[i] = sqrt(out->corr[i * n + i]);
    const double t = pe_t_quantile(0.5 + level / 2, out->df);
    int a = 0, b = 0;
    double most = -1;
    for (int i = 0; i < n; i++) {
        out->se[i] = sqrt(out->s2) * root[i] / norm[i];
        out->lo[i] = x[i] - t * out->se[i];
        out->hi[i] = x[i] + t * out->se[i];
        for (int j = 0; j < n; j++) {
            double *c = &out->corr[i * n + j];
            *c = i == j ? 1 : *c / (root[i] * root[j]);
            if (j > i && fabs(*c) > most) most = fabs(*c), a = i, b = j;
        }
    }
    out->intervals_ok = true;
    if (out->cond > 1e6 && n > 1) {
        bool pair[N] = {false};
        char names[110];
        pair[a] = pair[b] = true;
        join_names(p, pair, n, names, sizeof names);
        pe_diag_add(w, 0, 0, 0, "This data can barely tell %s apart, so treat their values and intervals with care.", names);
    }
    return true;
}

/* ---- curves ----------------------------------------------------------------- */

bool pe_band(const PeProblem *p, const double *free_values, const PeStats *s, double level, const PeBandRequest *r, double *x,
             double *y, double *ci, double *pi, double *sens) {
    const PeModel *m = p->m;
    if (r->eq < 0 || r->eq >= m->neq || r->n < 1 || r->run < 0 || r->run >= p->s->nrun || r->input < -1 ||
        r->input >= m->ninput)
        return false;
    const int n = pe_problem_nfree(p);
    if (n > N) return false;
    double *in = malloc(pe_predict_work(p) * sizeof *in);
    if (!in) return false;
    double *out = in + p->t->nin, *reg = out + p->t->nout;
    int index[N] = {0};
    for (int k = 0; k < m->nparam; k++) {
        index[k] = pe_problem_free_index(p, k, r->run);
        in[m->ninput + k] = free_values[index[k]];
    }
    memcpy(in, r->held, (size_t)m->ninput * sizeof *in);
    const bool bands = (ci || pi) && s && s->intervals_ok;
    const bool measured = m->sym[m->eq_sym[r->eq]].is_output;
    const double t = bands ? pe_t_quantile(0.5 + level / 2, s->df) : NAN;
    const double *row = out + r->eq * (1 + m->nparam);
    if (sens) memset(sens, 0, (size_t)r->n * (size_t)n * sizeof *sens);

    for (int i = 0; i < r->n; i++) {
        const double at = r->n == 1 ? r->from : r->from + (r->to - r->from) * i / (r->n - 1);
        if (x) x[i] = at;
        if (r->input >= 0) in[r->input] = at;
        pe_tape_eval(p->t, in, out, reg);
        if (y) y[i] = isfinite(row[0]) ? row[0] : NAN;
        double var = bands && isfinite(row[0]) ? 0 : NAN;
        for (int a = 0; a < m->nparam; a++) {
            if (sens) sens[i * n + index[a]] = isfinite(row[1 + a]) ? row[1 + a] * free_values[index[a]] : NAN;
            for (int b = 0; b < m->nparam && bands; b++) var += row[1 + a] * row[1 + b] * s->cov[index[a] * n + index[b]];
        }
        if (var < 0) var = 0; /* rounding */
        if (!isfinite(var)) var = NAN;
        if (ci) ci[i] = t * sqrt(var);
        if (pi) pi[i] = measured && bands ? t * sqrt(var + s->s2) : NAN;
    }
    free(in);
    return true;
}
