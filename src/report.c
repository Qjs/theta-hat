#include "report.h"
#include "core/likelihood.h"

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

const char *pe_report_boot_method(PeBootMethod m) {
    return m == PE_BOOT_RESIDUAL ? "residuals" : m == PE_BOOT_ROW ? "rows" : m == PE_BOOT_RUN ? "whole runs" : "from the fitted distribution";
}

void pe_report_boot_row(const PeView *v, int i, PeReportBoot *out) {
    const PeBootResult *b = v->boot;
    *out = (PeReportBoot){"-", "-", "-"};
    if (isnan(b->se[i])) return;
    const f64 middle = v->params[i] - b->bias[i];
    pe_format_estimate(middle, b->se[i], out->estimate, sizeof out->estimate);
    format_range(style_for(middle, b->se[i]), b->lo[i], b->hi[i], out->interval, sizeof out->interval);
    const f64 wider = 100 * ((b->hi[i] - b->lo[i]) / (v->stats->hi[i] - v->stats->lo[i]) - 1);
    snprintf(out->change, sizeof out->change, fabs(wider) < 0.5 ? "0%%" : "%+.0f%%", wider);
}

/* In standard errors: smaller differences do not change what a reader would conclude, and 500 refits
 * place a limit to about 0.1. */
#define MATTERS 0.25

void pe_report_boot_verdict(const PeView *v, char *out, size_t cap) {
    const PeBootResult *b = v->boot;
    const PeStats *s = v->stats;
    f64 moved = 0, biased = 0;
    int mover = -1, off = -1;
    for (int i = 0; i < b->nfree; i++) {
        if (isnan(b->se[i])) continue;
        const f64 move = fmax(fabs(b->lo[i] - s->lo[i]), fabs(b->hi[i] - s->hi[i])) / s->se[i], bias = fabs(b->bias[i]) / b->se[i];
        if (mover < 0 || move > moved) moved = move, mover = i;
        if (off < 0 || bias > biased) biased = bias, off = i;
    }
    if (cap) *out = 0;
    if (mover < 0 || off < 0) return;
    PeReportRow r;
    pe_report_row(v, mover, &r);
    int n;
    if (moved <= MATTERS)
        n = snprintf(out, cap, "The bootstrap agrees with the intervals of the fit: no limit moves by more than %.2f standard errors.", moved);
    else
        n = snprintf(out, cap, "The bootstrap moves the interval of %.80s by %.1f standard errors. %s", r.label, moved,
                     v->boot_warnings->n ? "Read the warning before you use it." : "Use the bootstrap intervals.");
    if (n < 0 || (size_t)n >= cap) return;
    pe_report_row(v, off, &r);
    if (biased <= MATTERS)
        snprintf(out + n, cap - (size_t)n, " The estimates need no correction: the largest bias, of %.80s, is %.0f%% of its standard error.", r.label,
                 100 * biased);
    else
        snprintf(out + n, cap - (size_t)n, " The fit tends to give %.80s too %s, by about %.0f%% of its standard error. The corrected value allows for that.",
                 r.label, b->bias[off] > 0 ? "high" : "low", 100 * biased);
}

/* ---- the likelihood ---------------------------------------------------------------- */

bool pe_report_column_sd(const PeView *v, int eq, char *out, size_t cap) {
    if (!v->model->by_column || !v->stats || !isfinite(v->stats->s2) || !pe_equation_measured(v->model, eq)) return false;
    const PeProblem p = {v->model, v->tape, v->data};
    snprintf(out, cap, "Residual standard deviation of %s: %.4g", pe_equation_name(v->model, eq), pe_column_sd(&p, v->stats, eq));
    return true;
}

const char *pe_report_objective(const PeCompared *f) {
    static const char *const names[] = {"Least squares", "Normal", "Lognormal", "Gamma"};
    return f->by_column ? "Least squares by column" : names[f->objective];
}

bool pe_report_scatter_row(const PeView *v, PeReportRow *out) {
    const PeStats *s = v->stats;
    const PeObjective o = v->model->objective;
    if (o == PE_LEAST_SQUARES || !s || !s->intervals_ok || !isfinite(s->scatter)) return false;
    int eq = 0;
    while (!pe_equation_measured(v->model, eq)) eq++;
    const char *name = pe_equation_name(v->model, eq);
    if (o == PE_GAMMA) snprintf(out->label, sizeof out->label, "Shape of %s", name);
    else snprintf(out->label, sizeof out->label, o == PE_LOGNORMAL ? "SD of log(%s)" : "SD of %s", name);
    pe_format_estimate(s->scatter, s->scatter_se, out->estimate, sizeof out->estimate);
    format_range(style_for(s->scatter, s->scatter_se), s->scatter_lo, s->scatter_hi, out->interval, sizeof out->interval);
    return true;
}

bool pe_report_likelihood(const PeView *v, char *out, size_t cap) {
    const PeStats *s = v->stats;
    if (cap) *out = 0;
    if (!s || !s->intervals_ok || !isfinite(s->loglik)) return false;
    if (isfinite(s->aicc)) snprintf(out, cap, "Log-likelihood %.3f, AICc %.3f", s->loglik, s->aicc);
    else snprintf(out, cap, "Log-likelihood %.3f", s->loglik);
    return true;
}

/* "A", or "A (gamma)" where the objectives differ and so tell the fits apart. */
static void fit_name(const PeComparison *c, int i, char *out, size_t cap) {
    bool differ = false;
    for (int k = 1; k < c->n; k++) differ = differ || c->fit[k].objective != c->fit[0].objective || c->fit[k].by_column != c->fit[0].by_column;
    const PeObjective o = c->fit[i].objective;
    if (differ) snprintf(out, cap, "%c (%s)", 'A' + c->fit[i].id, c->fit[i].by_column ? "by column" : o == PE_LEAST_SQUARES ? "least squares" : pe_objective_name(o));
    else snprintf(out, cap, "%c", 'A' + c->fit[i].id);
}

void pe_report_compare_verdict(const PeView *v, char *out, size_t cap) {
    const PeComparison *c = v->compared;
    if (cap) *out = 0;
    if (c->n < 2) {
        if (c->n) snprintf(out, cap, "One fit so far. Change the equation or the objective and fit again to compare the two.");
        return;
    }
    char best[40], next[40];
    fit_name(c, 0, best, sizeof best);
    fit_name(c, 1, next, sizeof next);
    const f64 behind = c->fit[1].behind;
    int close = 0;
    for (int i = 1; i < c->n; i++) close += c->fit[i].behind < 2;
    int n;
    if (close > 1)
        n = snprintf(out, cap, "%s has the lowest AICc, but %d others are within 2 of it: these data cannot tell them apart.", best, close);
    else if (close)
        n = snprintf(out, cap, "These data cannot tell %s and %s apart: their AICc differs by only %.1f.", best, next, behind);
    else
        n = snprintf(out, cap, "The data %s %s. The next, %s, has an AICc %.1f higher.", behind < 10 ? "favour" : "clearly favour", best, next, behind);
    if (n > 0 && (size_t)n < cap)
        snprintf(out + n, cap - (size_t)n, " This ranks only the fits listed and does not show that any of them is good: check the residuals too.");
}

/* Every fit of the comparison, the best first. */
static void comparison(PeText *t, const PeView *v) {
    const PeComparison *k = v->compared;
    char text[600];
    Columns c = {.text = t};
    pe_report_compare_verdict(v, text, sizeof text);
    pe_text_put(t, "\nComparison of %d fits to the same measurements\n%s\n", k->n, text);
    for (int pass = 0; pass < 2; pass++) {
        c.writing = pass;
        static const char *const titles[] = {"", "objective", "K", "log-likelihood", "AICc", "difference", "weight", "model"};
        for (int i = 0; i < ARRAY_LEN(titles); i++) cell(&c, titles[i]);
        end_row(&c);
        for (int i = 0; i < k->n; i++) {
            const PeCompared *f = &k->fit[i];
            snprintf(text, sizeof text, "%c%s", 'A' + f->id, f->id == v->compared_id ? " (this fit)" : "");
            cell(&c, text);
            cell(&c, f->by_column ? "least_squares by_column" : pe_objective_name(f->objective));
            const f64 numbers[] = {f->nlik, f->loglik, f->aicc, f->behind, f->share};
            static const char *const formats[] = {"%.0f", "%.3f", "%.3f", "%.2f", "%.3f"};
            for (int j = 0; j < ARRAY_LEN(numbers); j++) {
                snprintf(text, sizeof text, formats[j], numbers[j]);
                cell(&c, text);
            }
            cell(&c, f->equation);
            end_row(&c);
        }
    }
    pe_text_put(t, "K: parameters counted, with the size of the scatter. Weight: share of the support among these fits.\n");
}

static void bootstrap(PeText *t, const PeView *v) {
    const PeBootResult *b = v->boot;
    char text[600];
    Columns c = {.text = t};
    pe_text_put(t, "\nBootstrap: %d refits, drawing %s, seed %llu\n", b->refits, pe_report_boot_method(b->method), (unsigned long long)b->seed);
    if (b->failed) pe_text_put(t, "%d of the refits failed and are left out.\n", b->failed);
    for (int i = 0; i < v->boot_warnings->n; i++) pe_text_put(t, "Warning: %s\n", v->boot_warnings->items[i].msg);
    pe_report_boot_verdict(v, text, sizeof text);
    pe_text_put(t, "%s\nEstimate corrected for bias ± standard error, %g%% CI, change in its width\n", text, v->level * 100);
    for (int pass = 0; pass < 2; pass++) {
        c.writing = pass;
        for (int i = 0; i < b->nfree; i++) {
            PeReportRow r;
            PeReportBoot x;
            pe_report_row(v, i, &r);
            pe_report_boot_row(v, i, &x);
            cell(&c, r.label);
            cell(&c, x.estimate);
            cell(&c, x.interval);
            cell(&c, x.change);
            end_row(&c);
        }
    }
}

static void parameters(PeText *t, const PeView *v, bool sound) {
    const PeProblem p = {v->model, v->tape, v->data};
    Columns c = {.text = t};
    PeReportRow r;
    const int nfree = pe_problem_nfree(&p), rows = nfree + pe_report_scatter_row(v, &r);
    int widest = 0;
    for (int i = 0; i < rows; i++) {
        if (i < nfree) pe_report_row(v, i, &r);
        else pe_report_scatter_row(v, &r);
        widest = MAX(widest, visible(r.label));
    }
    if (sound) pe_text_put(t, "Parameters: estimate ± standard error (%g%% CI)\n", v->level * 100);
    else pe_text_put(t, "Values reached, not to be relied on without the message above\n");
    for (int pass = 0; pass < 2; pass++) {
        c.writing = pass;
        for (int i = 0; i < rows; i++) {
            char text[sizeof r.label * 2 + sizeof r.estimate];
            if (i < nfree) pe_report_row(v, i, &r);
            else pe_report_scatter_row(v, &r);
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
            f64 y, ci[2], pi[2];
            if (!pe_band(&p, v->params, v->stats, v->level, &r, NULL, &y, ci, pi, NULL)) return false;
            if (runs) {
                one_line(d->run_names[d->row_run[row]], text, sizeof text);
                cell(&c, text);
            }
            for (int k = 0; k <= m->ninput; k++) {
                snprintf(text, sizeof text, "%.10g", k < m->ninput ? in[k] : d->obs_y[i]);
                cell(&c, text);
            }
            Style s = style_for(y, fmin(y - ci[0], ci[1] - y));
            if (pass == 0) {
                alike = alike && s.kind == DECIMALS;
                fewest = MIN(fewest, s.digits);
                digits = MAX(digits, s.digits);
            } else if (alike) {
                s.digits = digits;
            }
            cell(&c, number(s, y, text, sizeof text));
            format_range(s, ci[0], ci[1], text, sizeof text);
            cell(&c, text);
            if (!weighted) {
                format_range(s, pi[0], pi[1], text, sizeof text);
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
    char likelihood[100];
    if (pe_report_likelihood(&v, likelihood, sizeof likelihood))
        pe_text_put(&t, "\n%s, counting %d parameters with the size of the scatter\n", likelihood, v.stats->nlik);
    if (sound && v.boot) bootstrap(&t, &v);
    if (v.compared->n > 1) comparison(&t, &v);
    if (sound && max_points > 0) {
        for (int eq = 0; eq < v.model->neq; eq++) {
            if (!pe_equation_measured(v.model, eq)) continue;
            pe_text_put(&t, "\nPredictions at the measurements%s\n", v.boot ? ", with the limits of the fit" : "");
            t.failed = !predictions(&t, &v, eq, max_points) || t.failed;
        }
        if (weighted) pe_text_put(&t, "No prediction intervals: the weight of a new measurement is not known.\n");
    }
    if (alone) {
        pe_text_put(&t, "\n");
        char line[160];
        for (int eq = 0; eq < v.model->neq; eq++)
            if (pe_report_column_sd(&v, eq, line, sizeof line)) pe_text_put(&t, "%s\n", line);
        if (v.stats && isfinite(v.stats->s2) && v.model->objective == PE_LEAST_SQUARES && !v.model->by_column)
            pe_text_put(&t, "Residual standard deviation%s: %.4g\n", weighted ? " for weight 1" : "", sqrt(v.stats->s2));
        if (sound) {
            pe_text_put(&t, "CI: confidence interval, for the true value.\n");
            if (!weighted) pe_text_put(&t, "PI: prediction interval, for one new measurement.\n");
        }
    }
    return pe_text_finish(&t);
}
