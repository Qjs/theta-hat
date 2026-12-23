#include "report.h"

#include "text.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- numbers ------------------------------------------------------------------ */

/* How to write a value whose uncertainty is known, so that no digit claims more than it does. */
typedef struct {
    enum { PLAIN, DECIMALS, POWER } kind;
    int digits;   /* after the point */
    int exponent; /* POWER: shared by all numbers written this way */
} Style;

/* The power of ten of x > 0 once it is rounded to two digits: 0.0996 counts as 0.10. */
static int power_of(f64 x) {
    char text[32];
    snprintf(text, sizeof text, "%.1e", x);
    return atoi(strchr(text, 'e') + 1);
}

static Style style_for(f64 value, f64 spread) {
    if (!isfinite(value) || !isfinite(spread) || spread <= 1e-10 * fabs(value)) return (Style){PLAIN, 0, 0};
    const int low = power_of(spread), high = power_of(fmax(fabs(value), spread));
    if (high < -300) return (Style){PLAIN, 0, 0};
    if (high >= 7 || high < -4) return (Style){POWER, MAX(high - low + 1, 0), high};
    return (Style){DECIMALS, MAX(1 - low, 0), 0};
}

static const char *number(Style s, f64 x, char *out, size_t cap) {
    if (!isfinite(x)) snprintf(out, cap, "no value");
    else if (s.kind == PLAIN) snprintf(out, cap, "%.10g", x);
    else snprintf(out, cap, "%.*f", s.digits, s.kind == POWER ? x / pow(10, s.exponent) : x);
    if (*out == '-' && !out[strspn(out, "-0.")]) memmove(out, out + 1, strlen(out)); /* not -0.00 */
    if (s.kind == POWER && isfinite(x)) {
        const size_t n = strlen(out);
        snprintf(out + n, cap - n, "e%+03d", s.exponent);
    }
    return out;
}

enum { NUMBER = 48, CELL = 3 * NUMBER };

void pe_format_estimate(f64 value, f64 se, char *out, size_t cap) {
    const Style s = style_for(value, se);
    char a[NUMBER], b[NUMBER];
    number(s, value, a, sizeof a);
    if (s.kind == PLAIN) snprintf(b, sizeof b, "%.2g", se);
    else number(s, se, b, sizeof b);
    snprintf(out, cap, "%s ± %s", a, b);
}

static void format_range(Style s, f64 lo, f64 hi, char *out, size_t cap) {
    char a[NUMBER], b[NUMBER];
    if (isfinite(lo) && isfinite(hi)) snprintf(out, cap, "(%s, %s)", number(s, lo, a, sizeof a), number(s, hi, b, sizeof b));
    else snprintf(out, cap, "no value");
}

/* ---- aligned columns ------------------------------------------------------------ */

enum { MAX_COLUMNS = PE_MAX_INPUTS + 6 };

/* Every row is given twice: first to measure the columns, then to write them. */
typedef struct {
    PeText *text;
    bool writing;
    int width[MAX_COLUMNS];
    int col, pad;
} Columns;

static int visible(const char *s) {
    int n = 0;
    for (; *s; s++) n += ((u8)*s & 0xC0) != 0x80; /* UTF-8 continuation bytes take no room */
    return n;
}

static void cell(Columns *c, const char *s) {
    const int n = visible(s);
    if (c->writing) {
        pe_text_put(c->text, "%*s%s", c->pad + 2, "", s);
        c->pad = c->width[c->col] - n;
    } else {
        c->width[c->col] = MAX(c->width[c->col], n);
    }
    c->col++;
}

static void end_row(Columns *c) {
    if (c->writing) pe_text_put(c->text, "\n");
    c->col = c->pad = 0;
}

/* Run names come from a file and may hold line breaks. */
static void one_line(const char *s, char *out, size_t cap) {
    snprintf(out, cap, "%s", s);
    for (char *p = out; *p; p++)
        if ((u8)*p < ' ' || *p == 127) *p = ' ';
}

/* ---- the report ------------------------------------------------------------------ */

void pe_report_row(const PeView *v, int i, PeReportRow *out) {
    const PeProblem p = {v->model, v->tape, v->data};
    int run = -1;
    const char *name = v->model->sym[v->model->param_sym[pe_problem_slot(&p, i, &run)]].name;
    char label[PE_NAME_CAP];
    one_line(run >= 0 ? v->data->run_names[run] : "", label, sizeof label);
    snprintf(out->label, sizeof out->label, run >= 0 ? "%s [%s]" : "%s", name, label);
    out->interval[0] = 0;
    if (!v->stats || !v->stats->intervals_ok) {
        snprintf(out->estimate, sizeof out->estimate, "%.6g", v->params[i]);
        return;
    }
    const PeStats *s = v->stats;
    pe_format_estimate(v->params[i], s->se[i], out->estimate, sizeof out->estimate);
    format_range(style_for(v->params[i], s->se[i]), s->lo[i], s->hi[i], out->interval, sizeof out->interval);
}

void pe_report_value(const PeView *v, int name, char *out, size_t cap) {
    if (cap) *out = 0;
    const int at = v->model->by_name[name];
    if (at < 0 || !v->params || !v->stats || !v->stats->intervals_ok) return;
    const PeSymbol *s = &v->model->sym[at];
    if (s->role == PE_FIXED) snprintf(out, cap, "%.10g", s->fixed);
    if (s->role != PE_PARAM) return;
    const PeProblem p = {v->model, v->tape, v->data};
    const int i = pe_problem_free_index(&p, s->slot, 0);
    number(style_for(v->params[i], v->stats->se[i]), v->params[i], out, cap);
}

static void parameters(PeText *t, const PeView *v, bool sound) {
    const PeProblem p = {v->model, v->tape, v->data};
    Columns c = {.text = t};
    PeReportRow r;
    int widest = 0;
    for (int i = 0; i < pe_problem_nfree(&p); i++) {
        pe_report_row(v, i, &r);
        widest = MAX(widest, visible(r.label));
    }
    if (sound) pe_text_put(t, "Parameters: estimate ± standard error (%g%% CI)\n", v->level * 100);
    else pe_text_put(t, "Values reached, not to be relied on without the message above\n");
    for (int pass = 0; pass < 2; pass++) {
        c.writing = pass;
        for (int i = 0; i < pe_problem_nfree(&p); i++) {
            char text[sizeof r.label * 2 + sizeof r.estimate];
            pe_report_row(v, i, &r);
            snprintf(text, sizeof text, "%s%*s = %s", r.label, widest - visible(r.label), "", r.estimate);
            cell(&c, text);
            if (sound) cell(&c, r.interval);
            end_row(&c);
        }
    }
}

/* One row for each measurement of an equation, at most most of them. A first pass finds a precision
 * that suits every row; rows of very different size keep their own. False without memory. */
static bool predictions(PeText *t, const PeView *v, int eq, int most) {
    const PeModel *m = v->model;
    const PeDataset *d = v->data;
    const PeProblem p = {m, v->tape, d};
    const bool runs = pe_table_column(v->table, "run") >= 0, weighted = m->weight_column >= 0;
    const char *name = pe_equation_name(m, eq);
    Columns c = {.text = t};
    int listed = 0, total = 0, fewest = INT_MAX, digits = 0;
    bool alike = true;
    for (int i = 0; i < d->nobs; i++) total += d->obs_eq[i] == eq;
    for (int pass = 0; pass < 3; pass++) {
        char text[CELL + PE_NAME_CAP];
        c.writing = pass == 2;
        if (pass == 1) {
            alike = alike && digits - fewest <= 2;
            memset(c.width, 0, sizeof c.width);
        }
        if (runs) cell(&c, "run");
        for (int k = 0; k < m->ninput; k++) cell(&c, pe_input_name(m, k));
        snprintf(text, sizeof text, "%s measured", name);
        cell(&c, text);
        snprintf(text, sizeof text, "%s predicted", name);
        cell(&c, text);
        snprintf(text, sizeof text, "%g%% CI", v->level * 100);
        cell(&c, text);
        if (!weighted) {
            snprintf(text, sizeof text, "%g%% PI", v->level * 100);
            cell(&c, text);
        }
        end_row(&c);
        listed = 0;
        for (int i = 0; i < d->nobs && listed < most; i++) {
            if (d->obs_eq[i] != eq) continue;
            listed++;
            const int row = d->obs_row[i];
            const f64 *in = d->in + row * m->ninput;
            const PeBandRequest r = {eq, -1, d->row_run[row], in, 0, 0, 1};
            f64 y, ci, pi;
            if (!pe_band(&p, v->params, v->stats, v->level, &r, NULL, &y, &ci, &pi, NULL)) return false;
            if (runs) {
                one_line(d->run_names[d->row_run[row]], text, sizeof text);
                cell(&c, text);
            }
            for (int k = 0; k <= m->ninput; k++) {
                snprintf(text, sizeof text, "%.10g", k < m->ninput ? in[k] : d->obs_y[i]);
                cell(&c, text);
            }
            Style s = style_for(y, ci);
            if (pass == 0) {
                alike = alike && s.kind == DECIMALS;
                fewest = MIN(fewest, s.digits);
                digits = MAX(digits, s.digits);
            } else if (alike) {
                s.digits = digits;
            }
            cell(&c, number(s, y, text, sizeof text));
            format_range(s, y - ci, y + ci, text, sizeof text);
            cell(&c, text);
            if (!weighted) {
                format_range(s, y - pi, y + pi, text, sizeof text);
                cell(&c, text);
            }
            end_row(&c);
        }
    }
    if (total > listed)
        pe_text_put(t, "  %d more measurement%s not listed.\n", total - listed, total - listed == 1 ? " is" : "s are");
    return true;
}

/* The model as written, without the blank space around it. */
static void model_text(PeText *t, const char *s) {
    s += strspn(s, " \t\r\n");
    size_t n = strlen(s);
    while (n && strchr(" \t\r\n", s[n - 1])) n--;
    pe_text_put(t, "%.*s\n\n", (int)n, s);
}

static void verdict(PeText *t, const PeView *v, bool sound) {
    const int nobs = v->data->nobs;
    pe_text_put(t, "%s %d measurement%s", v->note, nobs, nobs == 1 ? "" : "s");
    if (v->stats) pe_text_put(t, ", %g degree%s of freedom", v->stats->df, v->stats->df == 1 ? "" : "s");
    pe_text_put(t, ".\n");
    if (!sound)
        pe_text_put(t, "No standard errors or intervals: %s\n",
                    v->stats && v->stats->why_not[0] ? v->stats->why_not : "the fit did not finish.");
    for (int i = 0; i < v->warnings->n; i++) pe_text_put(t, "Warning: %s\n", v->warnings->items[i].msg);
    if (v->warnings->total > v->warnings->n) pe_text_put(t, "%d more warnings.\n", v->warnings->total - v->warnings->n);
    pe_text_put(t, "\n");
}

char *pe_report(const PeSession *s, bool alone, int max_points) {
    PeView v;
    pe_session_view(s, &v);
    if (!v.params || !v.data) return NULL;
    const bool sound = v.stats && v.stats->intervals_ok, weighted = v.model->weight_column >= 0;
    PeText t = {0};
    if (alone) {
        model_text(&t, pe_session_text(s));
        verdict(&t, &v, sound);
    }
    parameters(&t, &v, sound);
    if (sound && max_points > 0) {
        for (int eq = 0; eq < v.model->neq; eq++) {
            if (!pe_equation_measured(v.model, eq)) continue;
            pe_text_put(&t, "\nPredictions at the measurements\n");
            t.failed = !predictions(&t, &v, eq, max_points) || t.failed;
        }
        if (weighted) pe_text_put(&t, "No prediction intervals: the weight of a new measurement is not known.\n");
    }
    if (alone) {
        pe_text_put(&t, "\n");
        if (v.stats && isfinite(v.stats->s2))
            pe_text_put(&t, "Residual standard deviation%s: %.4g\n", weighted ? " for weight 1" : "", sqrt(v.stats->s2));
        if (sound) {
            pe_text_put(&t, "CI: confidence interval, for the true value.\n");
            if (!weighted) pe_text_put(&t, "PI: prediction interval, for one new measurement.\n");
        }
    }
    return pe_text_finish(&t);
}
