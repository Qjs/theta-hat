#include "core/plotdata.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pe_plot_depends(const PeModel *m, int eq, bool inputs[PE_MAX_INPUTS], bool *per_run) {
    uint32_t in[PE_MAX_EQUATIONS] = {0}; /* PE_MAX_INPUTS is 32 */
    bool run[PE_MAX_EQUATIONS] = {false};
    for (int e = 0; e <= eq; e++) { /* dependencies come first */
        const int root = m->sym[m->eq_sym[e]].node;
        int first = root;
        while (m->prog->nodes[first].a >= 0) first = m->prog->nodes[first].a;
        for (int i = first; i <= root; i++) {
            if (m->prog->nodes[i].op != PE_NAME) continue;
            const PeSymbol *y = &m->sym[m->by_name[m->prog->nodes[i].name]];
            if (y->role == PE_INPUT) in[e] |= UINT32_C(1) << y->slot;
            else if (y->role == PE_PARAM_RUN) run[e] = true;
            else if (y->role == PE_EQUATION) {
                in[e] |= in[y->slot];
                run[e] = run[e] || run[y->slot];
            }
        }
    }
    for (int k = 0; k < PE_MAX_INPUTS; k++) inputs[k] = in[eq] >> k & 1;
    *per_run = run[eq];
}

bool pe_plot_series_has(const PeDataset *d, const PeSeries *s, int row) {
    if (!s->any_run && d->row_run[row] != s->run) return false;
    for (int k = 0; k < d->ninput; k++)
        if (s->matters[k] && d->in[row * d->ninput + k] != s->held[k]) return false;
    return true;
}

static void label(const PeDataset *d, const PeModel *m, const PeSeries *all, int n, PeSeries *s) {
    bool runs = false;
    size_t len = 0;
    for (int i = 0; i < n; i++) runs = runs || (!s->any_run && all[i].run != all[0].run);
    if (runs) len = (size_t)snprintf(s->label, sizeof s->label, "%.40s", d->run_names[s->run]);
    for (int k = 0; k < d->ninput; k++) {
        bool differs = false;
        for (int i = 0; i < n; i++) differs = differs || (s->matters[k] && all[i].held[k] != all[0].held[k]);
        if (!differs || len >= sizeof s->label) continue;
        len += (size_t)snprintf(s->label + len, sizeof s->label - len, "%s%s = %g", len ? ", " : "", m->sym[m->input_sym[k]].name,
                                s->held[k]);
    }
}

int pe_plot_series(const PeDataset *d, const PeModel *m, int eq, int input, PeSeries *out, int cap, int *total) {
    *total = 0;
    if (cap < 1 || d->nrow < 1) return 0;
    const bool measured = m->sym[m->eq_sym[eq]].is_output;
    PeSeries base = {0};
    bool per_run;
    pe_plot_depends(m, eq, base.matters, &per_run);
    base.matters[input] = false;
    base.any_run = !measured && !per_run;

    bool *use = calloc((size_t)d->nrow, sizeof *use);
    int *first = malloc((size_t)d->nrow * sizeof *first); /* a row of each distinct curve */
    if (!use || !first) {
        free(use);
        free(first);
        return 0;
    }
    if (measured) {
        for (int o = 0; o < d->nobs; o++)
            if (d->obs_eq[o] == eq) use[d->obs_row[o]] = true;
    } else {
        memset(use, true, (size_t)d->nrow);
    }
    int n = 0;
    double from = INFINITY, to = -INFINITY;
    for (int r = 0; r < d->nrow; r++) {
        if (!use[r]) continue;
        const double *in = d->in + r * d->ninput, x = in[input];
        if (x < from) from = x;
        if (x > to) to = x;
        PeSeries s = base;
        s.run = d->row_run[r];
        memcpy(s.held, in, (size_t)d->ninput * sizeof *in);
        int k = 0;
        while (k < *total && !pe_plot_series_has(d, &s, first[k])) k++;
        if (k == *total) {
            first[(*total)++] = r;
            if (k >= cap) continue;
            s.from = s.to = x;
            out[n++] = s;
        } else if (k < n) {
            if (x < out[k].from) out[k].from = x;
            if (x > out[k].to) out[k].to = x;
        }
    }
    free(use);
    free(first);
    for (int i = 0; i < n; i++) {
        if (out[i].from == out[i].to) {
            out[i].from = from;
            out[i].to = to;
        }
        label(d, m, out, n, &out[i]);
    }
    return n;
}
