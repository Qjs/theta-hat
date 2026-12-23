#include "ui/plots.h"
#include "core/plotdata.h"
#include "ui/theme.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_SERIES = 12, POINTS = 200 };
typedef enum { TAB_NONE, TAB_FIT, TAB_EQUATIONS, TAB_RESIDUALS, TAB_SENSITIVITY } Tab;

/* What the user chose, by name so that it survives edits to the model. */
typedef struct {
    char eq[PE_NAME_CAP], x[PE_NAME_CAP];
} Choice;
static Choice choice[TAB_SENSITIVITY + 1];
static bool show_ci = true, show_pi = true;
static bool show_pi_weighted; /* off: weight 1 is often far from the weights in the data */
static int sens_series;

/* Curves for the tab on screen, worked out once per change. */
static struct {
    unsigned version;
    Tab tab;
    int eq, x, picked;
    int n, total;
    PeSeries series[MAX_SERIES];
    double px[MAX_SERIES][POINTS], py[MAX_SERIES][POINTS], ci[MAX_SERIES][POINTS], pi[MAX_SERIES][POINTS];
    double *sens;  /* POINTS x nfree */
    double *yhat;  /* by measurement; NULL when it cannot be computed */
    double *obs_x, *obs_y;
    int *obs;      /* measurement index of each point */
    bool curves;
    bool fresh;    /* just worked out: fit the axes */
} plot;

static const char *eq_name(const PeModel *m, int eq) { return m->sym[m->eq_sym[eq]].name; }
static bool eq_measured(const PeModel *m, int eq) { return m->sym[m->eq_sym[eq]].is_output; }
static const char *input_name(const PeModel *m, int k) { return m->sym[m->input_sym[k]].name; }

static void work_out(const PeView *v, Tab tab, int eq, int x, int picked) {
    if (plot.version == v->version && plot.tab == tab && plot.eq == eq && plot.x == x && plot.picked == picked) return;
    free(plot.sens);
    free(plot.yhat);
    free(plot.obs_x);
    free(plot.obs_y);
    free(plot.obs);
    memset(&plot, 0, sizeof plot);
    plot.version = v->version;
    plot.tab = tab;
    plot.eq = eq;
    plot.x = x;
    plot.picked = picked;
    plot.fresh = true;
    const PeDataset *d = v->data;
    const PeProblem p = {v->model, v->tape, d};
    const size_t nobs = (size_t)d->nobs;
    plot.obs_x = malloc(nobs * sizeof(double));
    plot.obs_y = malloc(nobs * sizeof(double));
    plot.obs = malloc(nobs * sizeof(int));
    if (v->params) {
        double *work = malloc(pe_predict_work(&p) * sizeof *work);
        plot.yhat = malloc(nobs * sizeof(double));
        int bad;
        if (!work || !plot.yhat || !pe_predict(&p, v->params, plot.yhat, NULL, work, &bad)) {
            free(plot.yhat);
            plot.yhat = NULL;
        }
        free(work);
    }
    if (x < 0 || tab == TAB_RESIDUALS) return;
    plot.n = pe_plot_series(d, v->model, eq, x, plot.series, MAX_SERIES, &plot.total);
    if (!v->params) return;
    const PeStats *st = v->stats && v->stats->intervals_ok ? v->stats : NULL;
    if (tab == TAB_SENSITIVITY) plot.sens = malloc((size_t)POINTS * (size_t)pe_problem_nfree(&p) * sizeof(double));
    plot.curves = true;
    for (int i = 0; i < plot.n && plot.curves; i++) {
        if (tab == TAB_SENSITIVITY && i != picked) continue;
        const PeSeries *s = &plot.series[i];
        const PeBandRequest r = {eq, x, s->run, s->held, s->from, s->to, POINTS};
        plot.curves = pe_band(&p, v->params, st, v->level, &r, plot.px[i], plot.py[i], st ? plot.ci[i] : NULL, st ? plot.pi[i] : NULL,
                              plot.sens);
    }
}

/* ---- choosing what to plot ----------------------------------------------------- */

static bool combo(const char *label, const char *const *names, int n, int *at, float width) {
    igAlignTextToFramePadding();
    igTextUnformatted(label, NULL);
    ui_same_line();
    igPushID_Str(label);
    igSetNextItemWidth(igGetFontSize() * width);
    const bool changed = igCombo_Str_arr("##combo", at, names, n, -1);
    igPopID();
    igSameLine(0, 16);
    return changed;
}

/* Finish the line of choices, which ends ready for another one. */
static void end_choices(void) { igDummy((ImVec2_c){0, 0}); }

/* Equations to offer: measured ones, sub-equations, or all. Returns a slot, or -1. */
static int choose_equation(const PeModel *m, Tab tab, const char *label) {
    const char *names[PE_MAX_EQUATIONS];
    int slots[PE_MAX_EQUATIONS], n = 0, at = 0;
    for (int pass = 0; pass < 2; pass++) /* measured ones first */
        for (int e = 0; e < m->neq; e++) {
            const bool measured = eq_measured(m, e);
            if (measured != (pass == 0)) continue;
            if ((tab == TAB_FIT || tab == TAB_RESIDUALS) && !measured) continue;
            if (tab == TAB_EQUATIONS && measured) continue;
            names[n] = eq_name(m, e);
            slots[n] = e;
            if (!strcmp(names[n], choice[tab].eq)) at = n;
            n++;
        }
    if (!n) return -1;
    if ((n > 1 || tab == TAB_EQUATIONS) && combo(label, names, n, &at, 9)) /* remember only what the user picked */
        snprintf(choice[tab].eq, sizeof choice[tab].eq, "%s", names[at]);
    return slots[at];
}

/* An input the equation depends on; residuals also offer the prediction, as -1. */
static int choose_x(const PeModel *m, Tab tab, int eq) {
    const char *names[PE_MAX_INPUTS + 1];
    int slots[PE_MAX_INPUTS + 1], n = 0, at = 0;
    bool matters[PE_MAX_INPUTS], per_run;
    if (tab == TAB_RESIDUALS) {
        names[n] = "Predicted value";
        slots[n++] = -1;
    }
    pe_plot_depends(m, eq, matters, &per_run);
    for (int k = 0; k < m->ninput; k++) {
        if (!matters[k]) continue;
        names[n] = input_name(m, k);
        slots[n++] = k;
    }
    if (!n) return -1;
    for (int i = 0; i < n; i++)
        if (!strcmp(names[i], choice[tab].x)) at = i;
    if (n > 1 && combo("Horizontal axis", names, n, &at, 9))
        snprintf(choice[tab].x, sizeof choice[tab].x, "%s", names[at]);
    return slots[at];
}

static void choose_level(PeSession *s, PeView *v) {
    static const char *const names[] = {"80%", "90%", "95%", "99%"};
    static const double levels[] = {0.80, 0.90, 0.95, 0.99};
    int at = 2;
    for (int i = 0; i < 4; i++)
        if (fabs(levels[i] - v->level) < 1e-9) at = i;
    if (!combo("Level", names, 4, &at, 4.5f)) return;
    pe_session_set_level(s, levels[at]);
    pe_session_view(s, v);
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

static ImPlotSpec_c marker_style(int i) {
    static const ImPlotMarker shapes[MAX_SERIES] = {
        ImPlotMarker_Circle, ImPlotMarker_Square, ImPlotMarker_Diamond, ImPlotMarker_Up,    ImPlotMarker_Down,     ImPlotMarker_Left,
        ImPlotMarker_Right,  ImPlotMarker_Cross,  ImPlotMarker_Plus,    ImPlotMarker_Asterisk, ImPlotMarker_Circle, ImPlotMarker_Square};
    ImPlotSpec_c s = style(i);
    s.Marker = shapes[i % MAX_SERIES];
    s.MarkerSize = 4.5f;
    s.LineWeight = 1;
    if (s.Marker >= ImPlotMarker_Cross) {
        s.MarkerLineColor = ui_series_color(i); /* these are lines only */
        s.LineWeight = 2;
    }
    return s;
}

/* A band, leaving gaps where it does not exist. */
static void band(const char *label, int i, const double *half, float alpha) {
    double lo[POINTS], hi[POINTS];
    for (int k = 0; k < POINTS; k++) {
        lo[k] = plot.py[i][k] - half[k];
        hi[k] = plot.py[i][k] + half[k];
    }
    ImPlotSpec_c s = style(i);
    s.FillColor.w = alpha; /* FillAlpha would be applied twice */
    for (int a = 0, b; a < POINTS; a = b + 1) {
        while (a < POINTS && !(isfinite(lo[a]) && isfinite(hi[a]))) a++;
        for (b = a; b < POINTS && isfinite(lo[b]) && isfinite(hi[b]);) b++;
        if (b - a > 1) ImPlot_PlotShaded_doublePtrdoublePtrdoublePtr(label, plot.px[i] + a, lo + a, hi + a, b - a, s);
    }
}

static void line(const char *label, const double *x, const double *y, int stride_first, int stride, ImPlotSpec_c s) {
    double part[POINTS];
    for (int a = 0, b; a < POINTS; a = b + 1) {
        while (a < POINTS && !isfinite(y[a * stride + stride_first])) a++;
        for (b = a; b < POINTS && isfinite(y[b * stride + stride_first]); b++) part[b] = y[b * stride + stride_first];
        if (b - a > 1) ImPlot_PlotLine_doublePtrdoublePtr(label, x + a, part + a, b - a, s);
    }
}

/* Points with a thin ring, so that overlapping ones stay apart. */
static void points(const char *label, int i, int first, int n) {
    ImPlot_PlotScatter_doublePtrdoublePtr(label, plot.obs_x + first, plot.obs_y + first, n, marker_style(i));
    ImPlot_PlotDummy(label, style(i)); /* the legend shows the last colour used: not the ring's */
}

static void series_label(const PeView *v, int i, char *out, size_t cap) {
    snprintf(out, cap, "%s##%d", plot.series[i].label[0] ? plot.series[i].label : eq_name(v->model, plot.eq), i);
}

static bool begin_plot(const char *x, const char *y, bool legend) {
    const float height = igGetContentRegionAvail().y;
    if (plot.fresh) ImPlot_SetNextAxesToFit();
    plot.fresh = false;
    if (!ImPlot_BeginPlot("##plot", (ImVec2_c){-1, height > 120 ? height : 120}, ImPlotFlags_NoTitle | ImPlotFlags_NoMouseText | (legend ? 0 : ImPlotFlags_NoLegend)))
        return false;
    ImPlot_SetupAxes(x, y, 0, 0);
    ImPlot_SetupLegend(ImPlotLocation_NorthEast, 0);
    return true;
}

/* Details of the measurement under the mouse, or else the position. */
static void hover(const PeView *v, int n) {
    if (!ImPlot_IsPlotHovered()) return;
    const ImVec2_c mouse = igGetMousePos();
    float best = 12 * 12;
    int at = -1;
    for (int k = 0; k < n; k++) {
        const ImVec2_c q = ImPlot_PlotToPixels_double(plot.obs_x[k], plot.obs_y[k], IMPLOT_AUTO, IMPLOT_AUTO);
        const float dx = q.x - mouse.x, dy = q.y - mouse.y, d2 = dx * dx + dy * dy;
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
        snprintf(text, sizeof text, "%s = %g", input_name(v->model, k), d->in[row * d->ninput + k]);
        igTextUnformatted(text, NULL);
    }
    snprintf(text, sizeof text, "%s = %g measured", eq_name(v->model, d->obs_eq[o]), d->obs_y[o]);
    igTextUnformatted(text, NULL);
    if (plot.yhat) {
        snprintf(text, sizeof text, "%s = %.6g predicted", eq_name(v->model, d->obs_eq[o]), plot.yhat[o]);
        igTextUnformatted(text, NULL);
    }
    igEndTooltip();
}

static void too_many(void) {
    if (plot.total <= plot.n) return;
    char text[120];
    snprintf(text, sizeof text, "Showing the first %d of %d curves.", plot.n, plot.total);
    ui_text(UI_WARN, text);
}

static void curves_tab(PeSession *s, PeView *v, Tab tab) {
    const PeModel *m = v->model;
    const int eq = choose_equation(m, tab, tab == TAB_FIT ? "Output" : "Equation");
    if (eq < 0) {
        ui_text(UI_DIM, "This model has no sub-equations. Every equation is compared with a data column and shown under Fit.");
        return;
    }
    const int x = choose_x(m, tab, eq);
    const bool bands = v->stats && v->stats->intervals_ok, measured = eq_measured(m, eq), weighted = m->weight_column >= 0;
    if (bands) {
        choose_level(s, v);
        igCheckbox("Confidence", &show_ci);
        igSetItemTooltip("%s", "Pointwise confidence band: where the true curve may lie at each point, taken one at a time.");
        if (measured) {
            ui_same_line();
            igCheckbox("Prediction", weighted ? &show_pi_weighted : &show_pi);
            igSetItemTooltip("%s", weighted
                                       ? "Pointwise prediction band: where one new measurement in the same run may fall, if its weight is 1."
                                       : "Pointwise prediction band: where one new measurement in the same run may fall.");
        }
    }
    end_choices();
    if (x < 0) {
        ui_text(UI_DIM, "This equation uses no input column, so there is no axis to draw it against.");
        return;
    }
    const bool pi = measured && (weighted ? show_pi_weighted : show_pi);
    work_out(v, tab, eq, x, 0);
    if (!v->params && tab == TAB_EQUATIONS) {
        ui_text(UI_DIM, "Fit the model to see this equation.");
        return;
    }
    too_many();
    if (v->params && !plot.curves) ui_text(UI_ERROR, "The curves could not be worked out.");
    if (bands && (show_ci || pi))
        ui_text(UI_DIM, weighted && pi ? "Bands are pointwise. The prediction band is for a measurement of weight 1."
                                                                     : "Bands are pointwise.");
    if (!plot.obs_x || !plot.obs_y || !plot.obs || !begin_plot(input_name(m, x), eq_name(m, eq), plot.n > 1)) return;
    const PeDataset *d = v->data;
    char label[120];
    for (int i = 0; i < plot.n && plot.curves; i++) { /* bands below, then lines, then points */
        series_label(v, i, label, sizeof label);
        if (bands && pi) band(label, i, plot.pi[i], 0.14f);
        if (bands && show_ci) band(label, i, plot.ci[i], 0.30f);
    }
    for (int i = 0; i < plot.n && plot.curves; i++) {
        series_label(v, i, label, sizeof label);
        line(label, plot.px[i], plot.py[i], 0, 1, style(i));
    }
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
        points(label, i, first, n - first);
    }
    hover(v, n);
    ImPlot_EndPlot();
}

static void residuals_tab(const PeView *v) {
    const PeModel *m = v->model;
    const PeDataset *d = v->data;
    const int eq = choose_equation(m, TAB_RESIDUALS, "Output"), x = choose_x(m, TAB_RESIDUALS, eq);
    end_choices();
    work_out(v, TAB_RESIDUALS, eq, x, 0);
    if (!v->params) {
        ui_text(UI_DIM, "Fit the model to see its residuals.");
        return;
    }
    if (!plot.yhat || !plot.obs_x || !plot.obs_y || !plot.obs) {
        ui_text(UI_ERROR, "The residuals could not be worked out.");
        return;
    }
    const bool weighted = m->weight_column >= 0;
    ui_text(UI_DIM, weighted ? "(Measured minus predicted) times the square root of the weight. A good model leaves no pattern."
                             : "Measured minus predicted. A good model leaves no pattern.");
    if (!begin_plot(x < 0 ? "Predicted value" : input_name(m, x), weighted ? "Weighted residual" : "Residual", d->nrun > 1 && d->nrun <= MAX_SERIES))
        return;
    const double zero = 0;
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
            plot.obs_y[n] = (d->obs_y[o] - plot.yhat[o]) * sqrt(d->obs_w[o]);
            plot.obs[n++] = o;
        }
        char label[120];
        snprintf(label, sizeof label, "%.60s##%d", groups > 1 ? d->run_names[r] : "Residual", r);
        points(label, r, first, n - first);
    }
    hover(v, n);
    ImPlot_EndPlot();
}

static void sensitivity_tab(const PeView *v) {
    const PeModel *m = v->model;
    const int eq = choose_equation(m, TAB_SENSITIVITY, "Equation"), x = choose_x(m, TAB_SENSITIVITY, eq);
    if (x < 0 || !v->params) {
        end_choices();
        ui_text(UI_DIM, x < 0 ? "This equation uses no input column, so there is no axis to draw it against." : "Fit the model to see its sensitivities.");
        return;
    }
    work_out(v, TAB_SENSITIVITY, eq, x, sens_series);
    if (sens_series >= plot.n) {
        sens_series = 0;
        work_out(v, TAB_SENSITIVITY, eq, x, 0);
    }
    if (plot.n > 1) {
        const char *names[MAX_SERIES];
        for (int i = 0; i < plot.n; i++) names[i] = plot.series[i].label;
        combo("At", names, plot.n, &sens_series, 11);
    }
    end_choices();
    too_many();
    ui_text(UI_DIM, "Each parameter times the slope of the equation with respect to it. A value of 2 means that raising the parameter by 1% raises the equation by about 0.02.");
    if (!plot.curves || !plot.sens) {
        ui_text(UI_ERROR, "The sensitivities could not be worked out.");
        return;
    }
    const PeProblem p = {m, v->tape, v->data};
    const int nfree = pe_problem_nfree(&p), at = plot.picked;
    int shown = 0, all = 0;
    char axis[160];
    snprintf(axis, sizeof axis, "Change in %s", eq_name(m, eq));
    if (!begin_plot(input_name(m, x), axis, true)) return;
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
    hover(v, 0);
    ImPlot_EndPlot();
    if (all > shown) igSetItemTooltip("Showing the first %d of %d parameters.", shown, all);
}

static void derivatives_tab(const PeView *v) {
    const PeModel *m = v->model;
    ui_text(UI_DIM, "Worked out from your equations. The fit and the intervals use these.");
    if (igBeginChild_Str("derivatives", (ImVec2_c){0, 0}, 0, ImGuiWindowFlags_HorizontalScrollbar)) {
        for (int e = 0; e < m->neq; e++) {
            for (int k = 0; k < m->nparam; k++) {
                const char *text = v->deriv_text[e * m->nparam + k];
                if (!text || !strcmp(text, "0")) continue;
                char head[2 * PE_NAME_CAP + 16];
                snprintf(head, sizeof head, "d %s / d %s", eq_name(m, e), m->sym[m->param_sym[k]].name);
                ui_text(UI_ACCENT, head);
                igPushFont(ui_font_mono, 0);
                igIndent(igGetFontSize());
                ui_text(UI_TEXT, text);
                igUnindent(igGetFontSize());
                igPopFont();
            }
        }
    }
    igEndChild();
}

void pe_plots_draw(PeSession *s) {
    PeView v;
    pe_session_view(s, &v);
    if (!v.model) {
        ui_text(UI_DIM, "Plots appear here once the model is valid.");
        return;
    }
    if (!igBeginTabBar("tabs", 0)) return;
    static const char *const names[] = {"Fit", "Equations", "Residuals", "Sensitivity"};
    for (int t = TAB_FIT; t <= TAB_SENSITIVITY; t++) {
        if (!igBeginTabItem(names[t - 1], NULL, 0)) continue;
        if (!v.data) ui_text(UI_DIM, v.table->ncol ? "Plots appear here once the data match the model." : "Load data to see it here.");
        else if (t == TAB_RESIDUALS) residuals_tab(&v);
        else if (t == TAB_SENSITIVITY) sensitivity_tab(&v);
        else curves_tab(s, &v, (Tab)t);
        igEndTabItem();
    }
    if (igBeginTabItem("Derivatives", NULL, 0)) {
        derivatives_tab(&v);
        igEndTabItem();
    }
    igEndTabBar();
}
