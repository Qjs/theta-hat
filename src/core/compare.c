#include "core/compare.h"
#include "core/likelihood.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void free_fit(PeCompared *f) {
    free(f->yhat);
    free(f->text);
    *f = (PeCompared){0};
}

void pe_compare_clear(PeComparison *c) {
    for (int i = 0; i < c->n; i++) free_fit(&c->fit[i]);
    free(c->cell);
    *c = (PeComparison){0};
}

/* The next line of text without its comment and the spaces around it. NULL at the end. */
static const char *next_line(const char **at, int *len) {
    const char *from = *at;
    if (!*from) return NULL;
    const char *end = from + strcspn(from, "\r\n");
    *at = end + strspn(end, "\r\n");
    int n = (int)strcspn(from, "#\r\n");
    while (n && (*from == ' ' || *from == '\t')) from++, n--;
    while (n && (from[n - 1] == ' ' || from[n - 1] == '\t')) n--;
    *len = n;
    return from;
}

/* Two texts that differ only in comments and spacing give the same. Caller frees. */
static char *plain_text(const char *text) {
    char *out = malloc(2 * strlen(text) + 2);
    if (!out) return NULL;
    size_t n = 0;
    int len;
    for (const char *line; (line = next_line(&text, &len));) {
        for (int i = 0; i < len; i++) {
            /* a space between two words means something: fixed k, objective gamma */
            const bool space = line[i] == ' ' || line[i] == '\t';
            if (!space) out[n++] = line[i];
            else if (line[i + 1] != ' ' && line[i + 1] != '\t' && !strchr("=+-*/^(),<>", line[i + 1]) && !strchr("=+-*/^(),<>", out[n - 1]))
                out[n++] = ' ';
        }
        if (len) out[n++] = '\n';
    }
    out[n] = 0;
    return out;
}

static void one_line(const char *text, char *out, size_t cap) {
    static const char skip[] = "objective";
    size_t n = 0;
    int len;
    out[0] = 0;
    for (const char *line; (line = next_line(&text, &len));) {
        const int word = (int)sizeof skip - 1;
        if (!len || (len > word && !strncmp(line, skip, (size_t)word) && (line[word] == ' ' || line[word] == '\t'))) continue;
        const int wrote = snprintf(out + n, cap - n, "%s%.*s", n ? "; " : "", len, line);
        if (wrote < 0 || (size_t)wrote >= cap - n) {
            strcpy(out + cap - 4, "...");
            return;
        }
        n += (size_t)wrote;
    }
}

static int by_cell(const void *a, const void *b) {
    const int *x = a, *y = b;
    return (x[0] > y[0]) - (x[0] < y[0]);
}

static void rank(PeComparison *c) {
    for (int i = 1; i < c->n; i++)
        for (int k = i; k > 0 && c->fit[k].aicc < c->fit[k - 1].aicc; k--) {
            const PeCompared f = c->fit[k];
            c->fit[k] = c->fit[k - 1];
            c->fit[k - 1] = f;
        }
    f64 total = 0;
    for (int i = 0; i < c->n; i++) {
        c->fit[i].behind = c->fit[i].aicc - c->fit[0].aicc;
        total += exp(-c->fit[i].behind / 2);
    }
    for (int i = 0; i < c->n; i++) c->fit[i].share = exp(-c->fit[i].behind / 2) / total;
}

void pe_compare_remove(PeComparison *c, int i) {
    if (i < 0 || i >= c->n) return;
    free_fit(&c->fit[i]);
    c->n--;
    memmove(c->fit + i, c->fit + i + 1, (size_t)(c->n - i) * sizeof *c->fit);
    c->fit[c->n] = (PeCompared){0};
    if (c->n) rank(c);
    else pe_compare_clear(c);
}

int pe_compare_add(PeComparison *c, const char *model_text, const PeProblem *p, const f64 *free_values, const PeStats *s, char *why, size_t cap) {
    const PeModel *m = p->m;
    const PeDataset *d = p->s;
    const int n = d->nobs;
    if (!s->intervals_ok) {
        snprintf(why, cap, "%s", s->why_not);
        return -1;
    }
    if (!isfinite(s->loglik)) {
        snprintf(why, cap, "The curve passes through every measurement, so there is no scatter to judge it by.");
        return -1;
    }
    if (!isfinite(s->aicc)) {
        snprintf(why, cap, "AICc needs at least %d measurements for this model.", s->nlik + 2);
        return -1;
    }
    PeCompared f = {.objective = m->objective, .by_column = m->by_column, .nlik = s->nlik, .loglik = s->loglik, .aicc = s->aicc, .scatter = s->scatter};
    int *order = malloc((size_t)n * 2 * sizeof *order), *cell = malloc((size_t)n * 2 * sizeof *cell); /* pairs of cell and measurement */
    f64 *work = malloc(pe_predict_work(p) * sizeof *work), *yhat = malloc((size_t)n * sizeof *yhat);
    f.yhat = malloc((size_t)n * 2 * sizeof *f.yhat);
    f.text = plain_text(model_text);
    int at = c->n, id = -1;
    if (!order || !cell || !work || !yhat || !f.yhat || !f.text || !pe_predict(p, free_values, yhat, NULL, work, NULL)) {
        snprintf(why, cap, "There is not enough memory.");
        goto done;
    }
    for (int i = 0; i < n; i++) {
        order[2 * i] = d->obs_row[i] * PE_MAX_COLUMNS + m->sym[m->eq_sym[d->obs_eq[i]]].column;
        order[2 * i + 1] = i;
    }
    qsort(order, (size_t)n, 2 * sizeof *order, by_cell);
    f.root = f.yhat + n;
    for (int i = 0; i < n; i++) {
        cell[i] = order[2 * i];
        cell[n + i] = order[2 * i] % PE_MAX_COLUMNS;
        f.yhat[i] = yhat[order[2 * i + 1]];
        f.root[i] = sqrt(d->obs_w[order[2 * i + 1]]);
    }
    if (c->n && (c->nobs != n || memcmp(c->cell, cell, (size_t)n * sizeof *cell) != 0)) {
        snprintf(why, cap, "It uses other measurements than the fits in the table. Remove those to begin with this one.");
        goto done;
    }
    for (int i = 0; i < c->n; i++)
        if (!strcmp(c->fit[i].text, f.text)) at = i;
    if (at == PE_MOST_COMPARED) {
        snprintf(why, cap, "The table is full. Remove one of its fits, then fit again.");
        goto done;
    }
    one_line(model_text, f.equation, sizeof f.equation);
    if (at < c->n) {
        id = c->fit[at].id;
        free_fit(&c->fit[at]);
    } else {
        bool used[PE_MOST_COMPARED] = {false};
        for (int i = 0; i < c->n; i++) used[c->fit[i].id] = true;
        for (id = 0; used[id]; id++) {}
        c->n++;
    }
    f.id = id;
    c->fit[at] = f;
    f.yhat = NULL; /* now the table's */
    f.text = NULL;
    if (!c->cell) {
        c->cell = cell;
        c->column = cell + n;
        c->nobs = n;
        cell = NULL;
    }
    rank(c);
done:
    free(order);
    free(cell);
    free(work);
    free(yhat);
    free(f.yhat);
    free(f.text);
    return id;
}

/* The scatter of one measurement. */
static f64 scatter_of(const PeCompared *f, int k) { return pe_objective_relative(f->objective) ? f->scatter : f->scatter / f->root[k]; }

f64 pe_compare_density(const PeComparison *c, int i, int column, f64 y) {
    const PeCompared *f = &c->fit[i];
    f64 sum = 0;
    int n = 0;
    for (int k = 0; k < c->nobs; k++) {
        if (c->column[k] != column) continue;
        n++;
        sum += pe_lik_density(f->objective, y, f->yhat[k], scatter_of(f, k));
    }
    return n ? sum / n : NAN;
}

f64 pe_compare_expected(const PeComparison *c, int i, int column, f64 from, f64 to) {
    const PeCompared *f = &c->fit[i];
    f64 sum = 0;
    for (int k = 0; k < c->nobs; k++)
        if (c->column[k] == column)
            sum += pe_lik_below(f->objective, to, f->yhat[k], scatter_of(f, k)) - pe_lik_below(f->objective, from, f->yhat[k], scatter_of(f, k));
    return sum;
}

bool pe_compare_is_sample(const PeComparison *c, int i, int column) {
    const PeCompared *f = &c->fit[i];
    int first = -1;
    for (int k = 0; k < c->nobs; k++) {
        if (c->column[k] != column) continue;
        if (first < 0) first = k;
        if (f->yhat[k] != f->yhat[first] || f->root[k] != f->root[first]) return false;
    }
    return first >= 0;
}
