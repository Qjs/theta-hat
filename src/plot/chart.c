#include "plot/chart.h"
#include "core/likelihood.h"
#include "q_util.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { MAX_SERIES = PE_CHART_SERIES, POINTS = 200 };

/* The chart on screen, worked out once per change. */
static struct {
    bool valid;
    u32 version;
    PeChart chart;
    int picked;
    int n, total;
    PeSeries series[MAX_SERIES];
    f64 px[MAX_SERIES][POINTS], py[MAX_SERIES][POINTS], ci[MAX_SERIES][2 * POINTS], pi[MAX_SERIES][2 * POINTS];
    f64 *sens; /* POINTS x nfree */
    f64 *yhat; /* by measurement; NULL when it cannot be computed */
    f64 *obs_x, *obs_y;
    int *obs;      /* measurement index of each point */
    bool curves;
    bool boot;     /* ci and pi come from the bootstrap */
    int banded, gaps; /* places done so far, of n * POINTS, and those without a band */
    f64 *work;     /* for pe_boot_limits; NULL without memory */
    bool fresh;    /* just worked out: fit the axes */
} plot;

void pe_chart_forget(void) {
    free(plot.sens);
    free(plot.yhat);
    free(plot.obs_x);
    free(plot.obs_y);
    free(plot.obs);
    free(plot.work);
    memset(&plot, 0, sizeof plot);
}

static void work_out(const PeView *v, const PeChart *c) {
    const int eq = c->eq, x = c->input, picked = c->kind == PE_CHART_SENSITIVITY ? c->series : 0;
    const bool boot = c->boot && v->boot && c->kind != PE_CHART_RESIDUALS && c->kind != PE_CHART_SENSITIVITY;
    if (plot.valid && plot.boot == boot && plot.version == v->version && plot.chart.kind == c->kind && plot.chart.eq == eq && plot.chart.input == x &&
        plot.picked == picked)
        return;
    pe_chart_forget();
    plot.valid = true;
    plot.version = v->version;
    plot.chart = *c;
    plot.picked = picked;
    plot.fresh = true;
    plot.boot = boot;
    const PeDataset *d = v->data;
    const PeProblem p = {v->model, v->tape, d};
    const size_t nobs = (size_t)d->nobs;
    plot.obs_x = malloc(nobs * sizeof(f64));
    plot.obs_y = malloc(nobs * sizeof(f64));
    plot.obs = malloc(nobs * sizeof(int));
    if (v->params) {
        f64 *work = malloc(pe_predict_work(&p) * sizeof *work);
        plot.yhat = malloc(nobs * sizeof(f64));
        int bad;
        if (!work || !plot.yhat || !pe_predict(&p, v->params, plot.yhat, NULL, work, &bad)) {
            free(plot.yhat);
            plot.yhat = NULL;
        }
        free(work);
    }
    if (x < 0 || c->kind == PE_CHART_RESIDUALS) return;
    plot.n = pe_plot_series(d, v->model, eq, x, plot.series, MAX_SERIES, &plot.total);
    if (!v->params) return;
    const PeStats *st = v->stats && v->stats->intervals_ok && !boot ? v->stats : NULL;
    if (boot) plot.work = malloc(pe_boot_limits_work(v->boot_fits) * sizeof *plot.work);
    if (c->kind == PE_CHART_SENSITIVITY) plot.sens = malloc((size_t)POINTS * (size_t)pe_problem_nfree(&p) * sizeof(f64));
    plot.curves = true;
    for (int i = 0; i < plot.n && plot.curves; i++) {
        if (c->kind == PE_CHART_SENSITIVITY && i != picked) continue;
        const PeSeries *s = &plot.series[i];
        const PeBandRequest r = {eq, x, s->run, s->held, s->from, s->to, POINTS};
        plot.curves = pe_band(&p, v->params, st, v->level, &r, plot.px[i], plot.py[i], st ? plot.ci[i] : NULL, st ? plot.pi[i] : NULL,
                              plot.sens);
    }
}

PeChartInfo pe_chart_prepare(const PeView *v, const PeChart *c) {
    work_out(v, c);
    PeChartInfo info = {plot.n, plot.total, plot.series, plot.obs_x && plot.obs_y && plot.obs, plot.boot, 1, plot.gaps, false};
    if (plot.boot && plot.n) {
        info.bands_done = (f64)plot.banded / (plot.n * POINTS);
        info.no_band = plot.gaps == plot.n * POINTS;
    }
    if (v->params) info.ok = info.ok && (c->kind == PE_CHART_RESIDUALS ? plot.yhat != NULL : plot.curves);
    if (c->kind == PE_CHART_SENSITIVITY) info.ok = info.ok && plot.sens;
    return info;
}

bool pe_chart_bands(const PeView *v, const PeChart *c, f64 budget_ms) {
    work_out(v, c);
    if (!plot.boot || !plot.curves) return true;
    const clock_t begin = clock();
    const int all = plot.n * POINTS;
    while (plot.banded < all) {
        const int i = plot.banded / POINTS, k = plot.banded % POINTS;
        f64 at[PE_MAX_INPUTS], *ci = plot.ci[i] + 2 * k, *pi = plot.pi[i] + 2 * k;
        memcpy(at, plot.series[i].held, sizeof at);
        at[c->input] = plot.px[i][k];
        ci[0] = ci[1] = pi[0] = pi[1] = NAN;
        if (!plot.work || !pe_boot_limits(v->boot_fits, c->eq, plot.series[i].run, at, v->level, ci, pi, plot.work)) plot.gaps++;
        if (++plot.banded == all) plot.fresh = true; /* the axes must show them too */
        else if ((f64)(clock() - begin) * 1000 / CLOCKS_PER_SEC >= budget_ms) return false;
    }
    return true;
}

void pe_chart_gaps(const PeView *v, const PeChart *c, char *out, size_t cap) {
    work_out(v, c);
    if (cap) *out = 0;
    if (!plot.boot || !plot.gaps) return;
    bool inputs[PE_MAX_INPUTS], per_run;
    pe_plot_depends(v->model, c->eq, inputs, &per_run);
    const char *name = pe_equation_name(v->model, c->eq);
    if (!plot.work) snprintf(out, cap, "There is not enough memory for the bootstrap bands.");
    else if (per_run && v->boot->method == PE_BOOT_RUN)
        snprintf(out, cap, "Drawing whole runs says nothing about parameters that belong to one run, so %s has no bootstrap bands.", name);
    else snprintf(out, cap, "The bootstrap gives no band where %s has no value in some of the refits.", name);
}

/* ---- drawing ------------------------------------------------------------------- */

static ImPlotSpec_c style(int i) {
    static ImPlotSpec *defaults;
    if (!defaults) defaults = ImPlotSpec_ImPlotSpec();
    ImPlotSpec_c s = *defaults;
    s.LineColor = s.FillColor = s.MarkerFillColor = ui_series_color(i);
    s.MarkerLineColor = ui_color(UI_FIELD); /* a thin ring keeps overlapping points apart */
    s.LineWeight = 2;
    return s;
}

enum { MANY = 300 }; /* measurements in a chart that cover each other and the curve */

static ImPlotSpec_c marker_style(int i, int all) {
    static const ImPlotMarker shapes[MAX_SERIES] = {
        ImPlotMarker_Circle, ImPlotMarker_Square, ImPlotMarker_Diamond, ImPlotMarker_Up,    ImPlotMarker_Down,     ImPlotMarker_Left,
        ImPlotMarker_Right,  ImPlotMarker_Cross,  ImPlotMarker_Plus,    ImPlotMarker_Asterisk, ImPlotMarker_Circle, ImPlotMarker_Square};
    ImPlotSpec_c s = style(i);
    s.Marker = shapes[i % MAX_SERIES];
    s.MarkerSize = 4.5f;
    s.LineWeight = 1;
    if (s.Marker >= ImPlotMarker_Cross) {
        s.MarkerLineColor = ui_series_color(i); /* these are lines only */
        s.LineWeight = all > MANY ? 1 : 2;
    }
    if (all > MANY) { /* small and faint, without a ring: where they are dense the colour builds up */
        s.MarkerSize = 2;
        s.MarkerLineColor = s.MarkerFillColor;
        s.MarkerFillColor.w = s.MarkerLineColor.w = fmaxf(0.2f, 0.4f * sqrtf((f32)MANY / (f32)all));
        if (s.Marker < ImPlotMarker_Cross) s.MarkerLineColor.w = 0;
    }
    return s;
}

/* A band, leaving gaps where it does not exist. */
static void band(const char *label, int i, const f64 *limits, f32 alpha) {
    f64 lo[POINTS], hi[POINTS];
    for (int k = 0; k < POINTS; k++) {
        lo[k] = limits[2 * k];
        hi[k] = limits[2 * k + 1];
    }
    ImPlotSpec_c s = style(i);
    s.FillColor.w = alpha; /* FillAlpha would be applied twice */
    for (int a = 0, b; a < POINTS; a = b + 1) {
        while (a < POINTS && !(isfinite(lo[a]) && isfinite(hi[a]))) a++;
        for (b = a; b < POINTS && isfinite(lo[b]) && isfinite(hi[b]);) b++;
        if (b - a > 1) ImPlot_PlotShaded_doublePtrdoublePtrdoublePtr(label, plot.px[i] + a, lo + a, hi + a, b - a, s);
    }
}

static void line(const char *label, const f64 *x, const f64 *y, int stride_first, int stride, ImPlotSpec_c s) {
    f64 part[POINTS];
    for (int a = 0, b; a < POINTS; a = b + 1) {
        while (a < POINTS && !isfinite(y[a * stride + stride_first])) a++;
        for (b = a; b < POINTS && isfinite(y[b * stride + stride_first]); b++) part[b] = y[b * stride + stride_first];
        if (b - a > 1) ImPlot_PlotLine_doublePtrdoublePtr(label, x + a, part + a, b - a, s);
    }
}

/* Points with a thin ring, so that overlapping ones stay apart, unless there are many. */
static void points(const char *label, int i, int first, int n, int all) {
    ImPlot_PlotScatter_doublePtrdoublePtr(label, plot.obs_x + first, plot.obs_y + first, n, marker_style(i, all));
    ImPlot_PlotDummy(label, style(i)); /* the legend shows the last colour used: not the ring's */
}

static void series_label(const PeView *v, int i, char *out, size_t cap) {
    snprintf(out, cap, "%s##%d", plot.series[i].label[0] ? plot.series[i].label : pe_equation_name(v->model, plot.chart.eq), i);
}

static bool begin_plot(const char *x, const char *y, bool legend, f32 height) {
    if (plot.fresh) ImPlot_SetNextAxesToFit();
    plot.fresh = false;
    if (!ImPlot_BeginPlot("##plot", (ImVec2_c){-1, height}, ImPlotFlags_NoTitle | ImPlotFlags_NoMouseText | (legend ? 0 : ImPlotFlags_NoLegend)))
        return false;
    ImPlot_SetupAxes(x, y, 0, 0);
    ImPlot_SetupLegend(ImPlotLocation_NorthEast, 0);
    return true;
}

/* Details of the measurement under the mouse, or else the position. */
static void hover(const PeView *v, int n) {
    if (!ImPlot_IsPlotHovered()) return;
    const ImVec2_c mouse = igGetMousePos();
    f32 best = 12 * 12;
    int at = -1;
    for (int k = 0; k < n; k++) {
        const ImVec2_c q = ImPlot_PlotToPixels_double(plot.obs_x[k], plot.obs_y[k], IMPLOT_AUTO, IMPLOT_AUTO);
        const f32 dx = q.x - mouse.x, dy = q.y - mouse.y, d2 = dx * dx + dy * dy;
        if (d2 < best) best = d2, at = k;
    }
    if (!igBeginTooltip()) return;
    if (at < 0) {
        const ImPlotPoint_c here = ImPlot_GetPlotMousePos(IMPLOT_AUTO, IMPLOT_AUTO);
        char where[80];
        snprintf(where, sizeof where, "%.4g, %.4g", here.x, here.y);
        igTextUnformatted(where, NULL);
        igEndTooltip();
        return;
    }
    const PeDataset *d = v->data;
    const int o = plot.obs[at], row = d->obs_row[o];
    char text[200];
    if (d->nrun > 1) snprintf(text, sizeof text, "Row %d, %.60s", row + 1, d->run_names[d->row_run[row]]);
    else snprintf(text, sizeof text, "Row %d", row + 1);
    igTextUnformatted(text, NULL);
    for (int k = 0; k < d->ninput; k++) {
        snprintf(text, sizeof text, "%s = %g", pe_input_name(v->model, k), d->in[row * d->ninput + k]);
        igTextUnformatted(text, NULL);
    }
    snprintf(text, sizeof text, "%s = %g measured", pe_equation_name(v->model, d->obs_eq[o]), d->obs_y[o]);
    igTextUnformatted(text, NULL);
    if (plot.yhat) {
        snprintf(text, sizeof text, "%s = %.6g predicted", pe_equation_name(v->model, d->obs_eq[o]), plot.yhat[o]);
        igTextUnformatted(text, NULL);
    }
    igEndTooltip();
}

/* The halo sets a line apart from points of its own colour below it. */
static void draw_lines(const PeView *v, bool halo) {
    char label[120];
    ImPlotSpec_c under = style(0);
    under.LineColor = ui_color(UI_FIELD);
    under.LineWeight = 5;
    for (int i = 0; i < plot.n && plot.curves && halo; i++) line("##halo", plot.px[i], plot.py[i], 0, 1, under);
    for (int i = 0; i < plot.n && plot.curves; i++) {
        series_label(v, i, label, sizeof label);
        line(label, plot.px[i], plot.py[i], 0, 1, style(i));
    }
}

static void draw_curves(const PeView *v, const PeChart *c, f32 height, bool interactive) {
    const PeModel *m = v->model;
    const int eq = c->eq, x = c->input;
    if (!plot.obs_x || !plot.obs_y || !plot.obs || !begin_plot(pe_input_name(m, x), pe_equation_name(m, eq), plot.n > 1, height)) return;
    const PeDataset *d = v->data;
    const bool bands = v->stats && v->stats->intervals_ok && (!plot.boot || plot.banded == plot.n * POINTS), measured = pe_equation_measured(m, eq), many = measured && d->nobs > MANY;
    char label[120];
    for (int i = 0; i < plot.n && plot.curves; i++) { /* bands below, then lines, then points; many points go below the lines */
        series_label(v, i, label, sizeof label);
        if (bands && c->pi) band(label, i, plot.pi[i], 0.14f);
        if (bands && c->ci) band(label, i, plot.ci[i], 0.30f);
    }
    if (!many) draw_lines(v, false);
    int n = 0;
    for (int i = 0; i < plot.n && measured; i++) {
        const int first = n;
        for (int o = 0; o < d->nobs; o++) {
            if (d->obs_eq[o] != eq || !pe_plot_series_has(d, &plot.series[i], d->obs_row[o])) continue;
            plot.obs_x[n] = d->in[d->obs_row[o] * d->ninput + x];
            plot.obs_y[n] = d->obs_y[o];
            plot.obs[n++] = o;
        }
        series_label(v, i, label, sizeof label);
        points(label, i, first, n - first, d->nobs);
    }
    if (many) draw_lines(v, true);
    if (interactive) hover(v, n);
    ImPlot_EndPlot();
}

static void draw_residuals(const PeView *v, const PeChart *c, f32 height, bool interactive) {
    const PeModel *m = v->model;
    const int eq = c->eq, x = c->input;
    const PeDataset *d = v->data;
    const bool weighted = m->weight_column >= 0;
    if (!plot.yhat || !plot.obs_x || !plot.obs_y || !plot.obs) return;
    if (!begin_plot(x < 0 ? "Predicted value" : pe_input_name(m, x), weighted ? "Weighted residual" : pe_objective_relative(m->objective) ? "Relative residual" : "Residual",
                    d->nrun > 1 && d->nrun <= MAX_SERIES, height))
        return;
    const f64 zero = 0;
    ImPlotSpec_c base = style(0);
    base.LineColor = ui_color(UI_DIM);
    base.LineWeight = 1;
    base.Flags = ImPlotInfLinesFlags_Horizontal;
    ImPlot_PlotInfLines_doublePtr("##zero", &zero, 1, base);
    int n = 0;
    const int groups = d->nrun <= MAX_SERIES ? d->nrun : 1; /* one colour per run while they can be told apart */
    for (int r = 0; r < groups; r++) {
        const int first = n;
        for (int o = 0; o < d->nobs; o++) {
            const int row = d->obs_row[o];
            if (d->obs_eq[o] != eq || (groups > 1 && d->row_run[row] != r)) continue;
            plot.obs_x[n] = x < 0 ? plot.yhat[o] : d->in[row * d->ninput + x];
            plot.obs_y[n] = pe_plot_residual(m->objective, d->obs_y[o], plot.yhat[o]) * (weighted ? sqrt(d->obs_w[o]) : 1); /* by column, in its own units */
            plot.obs[n++] = o;
        }
        char label[120];
        snprintf(label, sizeof label, "%.60s##%d", groups > 1 ? d->run_names[r] : "Residual", r);
        points(label, r, first, n - first, d->nobs);
    }
    if (interactive) hover(v, n);
    ImPlot_EndPlot();
}

static void draw_sensitivity(const PeView *v, const PeChart *c, f32 height, bool interactive) {
    const PeModel *m = v->model;
    const int eq = c->eq, x = c->input;
    if (!plot.curves || !plot.sens) return;
    const PeProblem p = {m, v->tape, v->data};
    const int nfree = pe_problem_nfree(&p), at = plot.picked;
    int shown = 0, all = 0;
    char axis[160];
    snprintf(axis, sizeof axis, "Change in %s", pe_equation_name(m, eq));
    if (!begin_plot(pe_input_name(m, x), axis, true, height)) return;
    for (int i = 0; i < nfree; i++) {
        bool any = false;
        for (int k = 0; k < POINTS && !any; k++) any = isfinite(plot.sens[k * nfree + i]) && plot.sens[k * nfree + i] != 0;
        if (!any) continue; /* it plays no part here */
        all++;
        if (shown == MAX_SERIES) continue;
        int run;
        const int slot = pe_problem_slot(&p, i, &run);
        char label[120];
        snprintf(label, sizeof label, "%s##%d", m->sym[m->param_sym[slot]].name, i);
        line(label, plot.px[at], plot.sens, i, nfree, style(shown++));
    }
    if (interactive) hover(v, 0);
    ImPlot_EndPlot();
    if (interactive && all > shown) igSetItemTooltip("Showing the first %d of %d parameters.", shown, all);
}

void pe_chart_draw(const PeView *v, const PeChart *c, f32 height, bool interactive) {
    work_out(v, c);
    if (c->kind == PE_CHART_RESIDUALS) draw_residuals(v, c, height, interactive);
    else if (c->kind == PE_CHART_SENSITIVITY) draw_sensitivity(v, c, height, interactive);
    else draw_curves(v, c, height, interactive);
}
