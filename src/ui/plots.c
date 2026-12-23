#include "ui/plots.h"
#include "plot/chart.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

typedef enum { TAB_NONE, TAB_FIT, TAB_EQUATIONS, TAB_RESIDUALS, TAB_SENSITIVITY } Tab;

/* What the user chose, by name so that it survives edits to the model. */
typedef struct {
    char eq[PE_NAME_CAP], x[PE_NAME_CAP];
} Choice;
static Choice choice[TAB_SENSITIVITY + 1];
static bool show_ci = true, show_pi = true;
static bool show_pi_weighted; /* off: weight 1 is often far from the weights in the data */
static int sens_series;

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
            const bool measured = pe_equation_measured(m, e);
            if (measured != (pass == 0)) continue;
            if ((tab == TAB_FIT || tab == TAB_RESIDUALS) && !measured) continue;
            if (tab == TAB_EQUATIONS && measured) continue;
            names[n] = pe_equation_name(m, e);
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
        names[n] = pe_input_name(m, k);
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

static float plot_height(void) {
    const float height = igGetContentRegionAvail().y;
    return height > 120 ? height : 120;
}

static void too_many(const PeChartInfo *info) {
    if (info->total <= info->n) return;
    char text[120];
    snprintf(text, sizeof text, "Showing the first %d of %d curves.", info->n, info->total);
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
    const bool bands = v->stats && v->stats->intervals_ok, measured = pe_equation_measured(m, eq), weighted = m->weight_column >= 0;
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
    const PeChart c = {tab == TAB_FIT ? PE_CHART_FIT : PE_CHART_EQUATION, eq, x, 0, show_ci, pi};
    const PeChartInfo info = pe_chart_prepare(v, &c);
    if (!v->params && tab == TAB_EQUATIONS) {
        ui_text(UI_DIM, "Fit the model to see this equation.");
        return;
    }
    too_many(&info);
    if (v->params && !info.ok) ui_text(UI_ERROR, "The curves could not be worked out.");
    if (bands && (show_ci || pi))
        ui_text(UI_DIM, weighted && pi ? "Bands are pointwise. The prediction band is for a measurement of weight 1."
                                                                     : "Bands are pointwise.");
    pe_chart_draw(v, &c, plot_height(), true);
}

static void residuals_tab(const PeView *v) {
    const PeModel *m = v->model;
    const int eq = choose_equation(m, TAB_RESIDUALS, "Output"), x = choose_x(m, TAB_RESIDUALS, eq);
    end_choices();
    const PeChart c = {.kind = PE_CHART_RESIDUALS, .eq = eq, .input = x};
    const PeChartInfo info = pe_chart_prepare(v, &c);
    if (!v->params) {
        ui_text(UI_DIM, "Fit the model to see its residuals.");
        return;
    }
    if (!info.ok) {
        ui_text(UI_ERROR, "The residuals could not be worked out.");
        return;
    }
    const bool weighted = m->weight_column >= 0;
    ui_text(UI_DIM, weighted ? "(Measured minus predicted) times the square root of the weight. A good model leaves no pattern."
                             : "Measured minus predicted. A good model leaves no pattern.");
    pe_chart_draw(v, &c, plot_height(), true);
}

static void sensitivity_tab(const PeView *v) {
    const PeModel *m = v->model;
    const int eq = choose_equation(m, TAB_SENSITIVITY, "Equation"), x = choose_x(m, TAB_SENSITIVITY, eq);
    if (x < 0 || !v->params) {
        end_choices();
        ui_text(UI_DIM, x < 0 ? "This equation uses no input column, so there is no axis to draw it against." : "Fit the model to see its sensitivities.");
        return;
    }
    PeChart c = {.kind = PE_CHART_SENSITIVITY, .eq = eq, .input = x, .series = sens_series};
    PeChartInfo info = pe_chart_prepare(v, &c);
    if (sens_series >= info.n) {
        c.series = sens_series = 0;
        info = pe_chart_prepare(v, &c);
    }
    if (info.n > 1) {
        const char *names[PE_CHART_SERIES];
        for (int i = 0; i < info.n; i++) names[i] = info.series[i].label;
        combo("At", names, info.n, &sens_series, 11);
    }
    end_choices();
    too_many(&info);
    ui_text(UI_DIM, "Each parameter times the slope of the equation with respect to it. A value of 2 means that raising the parameter by 1% raises the equation by about 0.02.");
    if (!info.ok) {
        ui_text(UI_ERROR, "The sensitivities could not be worked out.");
        return;
    }
    pe_chart_draw(v, &c, plot_height(), true);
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
                snprintf(head, sizeof head, "d %s / d %s", pe_equation_name(m, e), m->sym[m->param_sym[k]].name);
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
