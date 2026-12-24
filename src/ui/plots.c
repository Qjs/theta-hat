#include "ui/plots.h"
#include "plot/chart.h"
#include "plot/refits.h"
#include "plot/spread.h"
#include "q_util.h"
#include "report.h"
#include "ui/fingers.h"
#include "ui/math.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { TAB_NONE, TAB_FIT, TAB_EQUATIONS, TAB_RESIDUALS, TAB_SENSITIVITY, TAB_COMPARE } Tab;

/* What the user chose, by name so that it survives edits to the model. */
typedef struct {
    char eq[PE_NAME_CAP], x[PE_NAME_CAP];
} Choice;
static Choice choice[TAB_COMPARE + 1];
static bool show_ci = true, show_pi = true;
static bool show_pi_weighted; /* off: weight 1 is often far from the weights in the data */
static bool show_boot = true; /* bands from the bootstrap, once there is one */
static bool working;          /* on those bands */
static int sens_series;

/* ---- formulas ------------------------------------------------------------------ */

/* Formulas laid out for one state of the session. An empty one could not be laid out. */
typedef struct {
    PeMath *m;
    int n;
    u32 version;
    f32 size;
} Formulas;

/* Make room for n formulas. True when they must be laid out again. */
static bool stale(Formulas *f, const PeView *v, int n) {
    const f32 size = ui_math_size();
    if (f->m && f->n == n && f->version == v->version && f->size == size) return false;
    for (int i = 0; i < f->n; i++) pe_math_free(&f->m[i]);
    free(f->m);
    f->m = calloc((size_t)n, sizeof *f->m);
    f->n = f->m ? n : 0;
    f->version = v->version;
    f->size = size;
    return f->m != NULL;
}

/* Every equation, with the fitted numbers in it when there are any to rely on. */
static const Formulas *equations(const PeView *v, bool fitted) {
    static Formulas all[2];
    Formulas *f = &all[fitted];
    const PeModel *m = v->model;
    if (!stale(f, v, m->neq)) return f;
    char(*values)[PE_NAME_CAP] = calloc((size_t)m->prog->nname + 1, sizeof *values);
    for (int i = 0; values && fitted && i < m->prog->nname; i++) pe_report_value(v, i, values[i], sizeof values[i]);
    for (int e = 0; values && e < m->neq; e++)
        pe_math_equation(&f->m[e], &ui_math_measure, f->size, pe_equation_name(m, e), NULL, m->prog, m->sym[m->eq_sym[e]].node,
                         (const char(*)[PE_NAME_CAP])values);
    free(values);
    return f;
}

/* The equation being plotted and the sub-equations it uses, side by side while there is room. */
static void plotted_equations(const PeView *v, int eq) {
    const PeModel *m = v->model;
    const Formulas *f = equations(v, true);
    if (!f->n) return;
    bool used[PE_MAX_EQUATIONS] = {false};
    used[eq] = true;
    int order[PE_MAX_EQUATIONS], n = 0;
    for (int e = eq; e >= 0; e--) { /* an equation comes after those it uses */
        if (!used[e]) continue;
        const int node = m->sym[m->eq_sym[e]].node;
        for (int i = pe_subtree_first(m->prog, node); i <= node; i++) {
            if (m->prog->nodes[i].op != PE_NAME) continue;
            const PeSymbol *s = &m->sym[m->by_name[m->prog->nodes[i].name]];
            if (s->role == PE_EQUATION) used[s->slot] = true;
        }
        if (f->m[e].n) order[n++] = e;
    }
    if (!n) return;
    /* Lines first, to know the height. A long model scrolls rather than push the plot away. */
    const f32 gap = 2 * f->size, room = igGetContentRegionAvail().x, space = igGetStyle()->ItemSpacing.y;
    int line[PE_MAX_EQUATIONS];
    f32 up[PE_MAX_EQUATIONS] = {0}, down[PE_MAX_EQUATIONS] = {0}, x = 0, widest = 0, height = 0;
    int lines = 0;
    for (int i = 0; i < n; i++) {
        const PeMath *q = &f->m[order[i]];
        if (i && x + gap + q->w > room) {
            lines++;
            x = 0;
        }
        line[i] = lines;
        x += (x > 0 ? gap : 0) + q->w;
        widest = fmaxf(widest, x);
        up[lines] = fmaxf(up[lines], q->up);
        down[lines] = fmaxf(down[lines], q->down);
    }
    for (int i = 0; i <= lines; i++) height += up[i] + down[i] + space;
    if (widest > room) height += igGetStyle()->ScrollbarSize;
    const f32 most = igGetContentRegionAvail().y * 0.4f;
    if (igBeginChild_Str("equations", (ImVec2_c){0, fminf(height, most)}, 0, ImGuiWindowFlags_HorizontalScrollbar)) {
        const ImVec2_c from = igGetCursorPos();
        f32 y = from.y;
        x = from.x;
        for (int i = 0; i < n; i++) {
            const PeMath *q = &f->m[order[i]];
            if (i && line[i] != line[i - 1]) {
                y += up[line[i - 1]] + down[line[i - 1]] + space;
                x = from.x;
            }
            igSetCursorPos((ImVec2_c){x, y + up[line[i]] - q->up});
            ui_math(q);
            x += q->w + gap;
        }
    }
    igEndChild();
    if (v->stats && v->stats->intervals_ok) igSetItemTooltip("%s", "With the fitted values, rounded as in Results. A parameter with one value per run keeps its name.");
}

/* ---- choosing what to plot ----------------------------------------------------- */

/* Every choice leaves the cursor behind it. Go to the next line if the next one does not fit there. */
static void make_room(f32 width) {
    const f32 x = igGetCursorPosX(), left = igGetCursorStartPos().x;
    if (x > left + 1 && width > igGetContentRegionAvail().x) igNewLine();
}
static f32 text_width(const char *text) { return igCalcTextSize(text, NULL, false, -1).x; }

static bool check(const char *label, bool *on, const char *hint) {
    make_room(text_width(label) + igGetFrameHeight() + igGetStyle()->ItemInnerSpacing.x);
    const bool changed = igCheckbox(label, on);
    igSetItemTooltip("%s", hint);
    ui_same_line();
    return changed;
}

static bool combo(const char *label, const char *const *names, int n, int *at, f32 width) {
    make_room(text_width(label) + igGetStyle()->ItemSpacing.x + igGetFontSize() * width);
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
            if ((tab == TAB_FIT || tab == TAB_RESIDUALS || tab == TAB_COMPARE) && !measured) continue;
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
    static const f64 levels[] = {0.80, 0.90, 0.95, 0.99};
    int at = 2;
    for (int i = 0; i < 4; i++)
        if (fabs(levels[i] - v->level) < 1e-9) at = i;
    if (!combo("Level", names, 4, &at, 4.5f)) return;
    pe_session_set_level(s, levels[at]);
    pe_session_view(s, v);
}

/* The rest of the pane, or more than that where a small screen would squeeze the plot. */
static void plot(const PeView *v, const PeChart *c) {
    const f32 room = igGetContentRegionAvail().y, least = ui_compact() ? 230 : 120, height = MAX(room, least);
    pe_fingers_plot(height);
    pe_chart_draw(v, c, height, true);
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
    if (x < 0 && tab == TAB_FIT) {
        end_choices();
        ui_text(UI_DIM, "This equation uses no input column, so its measurements are shown as a histogram, with every fit in the Compare tab.");
        plotted_equations(v, eq);
        pe_spread_draw(v, eq);
        return;
    }
    const bool bands = v->stats && v->stats->intervals_ok, measured = pe_equation_measured(m, eq), weighted = m->weight_column >= 0;
    if (bands) {
        choose_level(s, v);
        check("Confidence", &show_ci, "Pointwise confidence band: where the true curve may lie at each point, taken one at a time.");
        if (measured)
            check("Prediction", weighted ? &show_pi_weighted : &show_pi,
                  weighted ? "Pointwise prediction band: where one new measurement in the same run may fall, if its weight is 1."
                           : "Pointwise prediction band: where one new measurement in the same run may fall.");
    }
    if (bands && v->boot) check("Bootstrap", &show_boot, "Take the bands from the refits of the bootstrap instead of the standard errors of the fit.");
    end_choices();
    if (x < 0) {
        ui_text(UI_DIM, "This equation uses no input column, so there is no axis to draw it against.");
        plotted_equations(v, eq);
        return;
    }
    const bool pi = measured && (weighted ? show_pi_weighted : show_pi);
    const PeChart c = {tab == TAB_FIT ? PE_CHART_FIT : PE_CHART_EQUATION, eq, x, 0, show_ci, pi, show_boot && (show_ci || pi)};
    working = !pe_chart_bands(v, &c, 8);
    const PeChartInfo info = pe_chart_prepare(v, &c);
    if (!v->params && tab == TAB_EQUATIONS) {
        ui_text(UI_DIM, "Fit the model to see this equation.");
        return;
    }
    plotted_equations(v, eq);
    too_many(&info);
    if (v->params && !info.ok) ui_text(UI_ERROR, "The curves could not be worked out.");
    if (bands && (show_ci || pi)) {
        char text[300], from[60] = "";
        if (working) {
            snprintf(text, sizeof text, "Working out the bootstrap bands: %.0f%%", 100 * info.bands_done);
        } else {
            if (info.boot) snprintf(from, sizeof from, ", from %d bootstrap refits", v->boot->refits - v->boot->failed);
            snprintf(text, sizeof text, "Bands are pointwise%s.%s", from, weighted && pi ? " The prediction band is for a measurement of weight 1." : "");
        }
        if (!info.no_band) ui_text(UI_DIM, text);
        if (!working && info.gaps) {
            pe_chart_gaps(v, &c, text, sizeof text);
            ui_text(UI_WARN, text);
        }
        for (int i = 0; i < v->boot_warnings->n && info.boot && !info.no_band && !working; i++) ui_text(UI_WARN, v->boot_warnings->items[i].msg);
    }
    plot(v, &c);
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
    ui_text(UI_DIM, weighted                      ? "(Measured minus predicted) times the square root of the weight. A good model leaves no pattern."
                    : m->objective == PE_LOGNORMAL ? "The logarithm of measured over predicted. A good model leaves no pattern."
                    : m->objective == PE_GAMMA     ? "Measured minus predicted, over predicted. A good model leaves no pattern."
                                                   : "Measured minus predicted. A good model leaves no pattern.");
    plot(v, &c);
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
    plot(v, &c);
}

static void bootstrap_tab(PeSession *s, PeView *v) {
    PeBootOptions o = v->boot_options;
    int method = (int)o.method, amount = 1, seed = (int)o.seed;
    const bool fitted = v->model->objective != PE_LEAST_SQUARES; /* the objective names a distribution to draw from */
    const char *const methods[] = {fitted ? "Fitted distribution" : "Residuals", "Rows", "Whole runs"};
    static const char *const amounts[] = {"500", "2,000", "10,000"};
    static const int refits[] = {500, 2000, 10000};
    for (int i = 0; i < ARRAY_LEN(refits); i++)
        if (refits[i] == o.refits) amount = i;
    if (!v->params || !v->stats || !v->stats->intervals_ok) {
        ui_text(UI_DIM, !v->params ? "Fit the model first. The bootstrap then refits many data sets drawn from yours, to check the intervals."
                                   : "The bootstrap needs a fit with standard errors. See the message under Status.");
        return;
    }
    if (v->boot_running) {
        char text[80];
        snprintf(text, sizeof text, "%d of %d refits", v->boot_done, v->boot_refits);
        if (igButton("Cancel", (ImVec2_c){0, 0})) pe_session_cancel(s);
        ui_same_line();
        igProgressBar((f32)v->boot_done / (f32)MAX(v->boot_refits, 1), (ImVec2_c){-1, 0}, text);
        return;
    }
    const int ways = v->data->nrun > 1 ? 3 : 2;
    method = MIN(method, ways - 1);
    combo("Draw", methods, ways, &method, 10.5f);
    igSetItemTooltip("%s%s", fitted ? "Fitted distribution: new measurements come from the distribution of your objective.\n"
                                    : "Residuals: the errors are independent and equally large.\n",
                           "Rows: the rows are independent, but errors may differ in size.\n"
                           "Whole runs: rows within a run may be related.");
    combo("Refits", amounts, 3, &amount, 5);
    make_room(text_width("Seed") + igGetStyle()->ItemSpacing.x + igGetFontSize() * 4);
    igAlignTextToFramePadding();
    igTextUnformatted("Seed", NULL);
    ui_same_line();
    igSetNextItemWidth(igGetFontSize() * 4);
    if (igInputInt("##seed", &seed, 0, 0, 0)) seed = MAX(seed, 0);
    igSetItemTooltip("%s", "The same seed draws the same data sets again.");
    o = (PeBootOptions){(PeBootMethod)method, refits[amount], (u64)seed};
    pe_session_set_boot_options(s, &o);
    ui_flow(text_width("Bootstrap") + 2 * igGetStyle()->FramePadding.x, 16);
    if (ui_primary_button("Bootstrap")) {
        if (!method && fitted) o.method = PE_BOOT_FITTED;
        pe_session_bootstrap(s, &o);
        pe_session_view(s, v);
    }
    if (v->boot_note[0]) ui_text(UI_WARN, v->boot_note);
    if (!v->boot) {
        if (!v->boot_running) ui_text(UI_DIM, "Refits many data sets drawn from yours and compares their spread with the standard errors of the fit.");
        return;
    }
    char text[600];
    for (int i = 0; i < v->boot_warnings->n; i++) ui_text(UI_WARN, v->boot_warnings->items[i].msg);
    pe_report_boot_verdict(v, text, sizeof text);
    ui_text(UI_TEXT, text);
    pe_refits_draw(v);
}

enum { REMOVE_ALL = -1, REMOVE_NONE = -2 };

/* The fits so far, best first. Returns the position of one to remove, or one of the above. */
static int compared_fits(const PeView *v) {
    static const char *const titles[] = {"Fit", "Objective", "Model", "K", "Log-likelihood", "AICc", "Difference", "Weight", ""};
    static const char *const hints[] = {NULL, NULL, NULL,
                                        "Parameters counted, with the size of the scatter.",
                                        "How probable the fit makes these measurements, as a logarithm. Higher is better.",
                                        "The log-likelihood with a charge for every parameter, corrected for few measurements. Lower is better.",
                                        "How far the AICc is above the lowest. Below 2, the fits are about equally good.",
                                        "The fit's share of the support, among the fits listed here.", NULL};
    int removed = REMOVE_NONE;
    const PeComparison *c = v->compared;
    const f32 line = igGetTextLineHeightWithSpacing() + 6, most = fmaxf(igGetContentRegionAvail().y * 0.4f, 3 * line);
    if (!igBeginTable("compared", ARRAY_LEN(titles), ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY,
                      (ImVec2_c){0, fminf((f32)(c->n + 1) * line + 4, most)}, 0))
        return removed;
    for (int i = 0; i < ARRAY_LEN(titles); i++) igTableSetupColumn(titles[i], 0, 0, 0);
    igTableSetupScrollFreeze(0, 1);
    igTableNextRow(ImGuiTableRowFlags_Headers, 0);
    for (int i = 0; i < ARRAY_LEN(titles); i++) {
        if (!igTableSetColumnIndex(i)) continue;
        if (i == ARRAY_LEN(titles) - 1) {
            if (c->n > 1 && igSmallButton("Clear")) removed = REMOVE_ALL;
            continue;
        }
        igTableHeader(titles[i]);
        if (hints[i]) igSetItemTooltip("%s", hints[i]);
    }
    for (int i = 0; i < c->n; i++) {
        const PeCompared *f = &c->fit[i];
        igPushID_Int(f->id);
        igTableNextRow(0, 0);
        if (igTableSetColumnIndex(0)) {
            igTextColored(ui_series_color(f->id), "%c", 'A' + f->id);
            if (f->id == v->compared_id) {
                ui_same_line();
                igTextColored(ui_color(UI_DIM), "current");
            }
        }
        if (igTableSetColumnIndex(1)) igTextUnformatted(pe_report_objective(f), NULL);
        if (igTableSetColumnIndex(2)) {
            enum { SHOWN = 44 };
            const bool cut = strlen(f->equation) > SHOWN;
            igText("%.*s%s", SHOWN, f->equation, cut ? "..." : "");
            if (cut) igSetItemTooltip("%s", f->equation);
        }
        if (igTableSetColumnIndex(3)) igText("%d", f->nlik);
        if (igTableSetColumnIndex(4)) igText("%.2f", f->loglik);
        if (igTableSetColumnIndex(5)) igText("%.2f", f->aicc);
        if (igTableSetColumnIndex(6)) igText("%.2f", f->behind);
        if (igTableSetColumnIndex(7)) igText(f->share < 0.001 ? "< 0.1%%" : "%.1f%%", 100 * f->share);
        if (igTableSetColumnIndex(8) && igSmallButton("Remove")) removed = i;
        igPopID();
    }
    igEndTable();
    return removed;
}

static void compare_tab(PeSession *s, PeView *v) {
    const int eq = choose_equation(v->model, TAB_COMPARE, "Output");
    end_choices();
    if (v->compared_note[0]) {
        char text[400];
        snprintf(text, sizeof text, "The current fit is not in the table. %s", v->compared_note);
        ui_text(UI_WARN, text);
    }
    if (v->compared->n) {
        char text[600];
        pe_report_compare_verdict(v, text, sizeof text);
        ui_text(UI_TEXT, text);
        const int removed = compared_fits(v);
        if (removed != REMOVE_NONE) {
            pe_session_compare_remove(s, removed);
            pe_session_view(s, v);
        }
    } else if (!v->compared_note[0]) {
        ui_text(UI_DIM, "Each fit you make of these data is listed here, to compare equations and objectives.");
    }
    pe_spread_draw(v, eq);
}

enum { LONGEST = 2000 }; /* characters; a longer formula is easier to read as text */

/* The derivative of every equation by every parameter. Those left empty are shown as text. */
static const Formulas *derivatives(const PeView *v) {
    static Formulas f;
    const PeModel *m = v->model;
    if (!stale(&f, v, m->neq * m->nparam)) return &f;
    for (int i = 0; i < f.n; i++) {
        const char *text = v->deriv_text[i], *name = pe_equation_name(m, i / m->nparam);
        char line[LONGEST + PE_NAME_CAP + 4];
        if (!text || !strcmp(text, "0") || strlen(text) > LONGEST) continue;
        snprintf(line, sizeof line, "%s = %s", name, text);
        PeProgram p;
        PeDiags d;
        pe_diag_clear(&d);
        if (pe_parse(line, strlen(line), &p, &d))
            pe_math_equation(&f.m[i], &ui_math_measure, f.size, name, m->sym[m->param_sym[i % m->nparam]].name, &p, p.st[0].node, NULL);
        pe_program_free(&p);
    }
    return &f;
}

static void derivatives_tab(const PeView *v) {
    const PeModel *m = v->model;
    ui_text(UI_DIM, "Worked out from your equations. The fit and the intervals use these.");
    const Formulas *whole = equations(v, false), *slopes = m->nparam ? derivatives(v) : NULL;
    if (igBeginChild_Str("derivatives", (ImVec2_c){0, 0}, 0, ImGuiWindowFlags_HorizontalScrollbar)) {
        const f32 space = igGetFontSize() * 0.6f;
        for (int e = m->neq - 1; e >= 0; e--) { /* each before the sub-equations it uses */
            if (e < m->neq - 1) igSeparator();
            igDummy((ImVec2_c){0, space / 4});
            if (whole->n && whole->m[e].n) ui_math(&whole->m[e]);
            igIndent(2 * igGetFontSize());
            for (int k = 0; k < m->nparam; k++) {
                const int i = e * m->nparam + k;
                const char *text = v->deriv_text[i];
                if (!text || !strcmp(text, "0")) continue;
                igDummy((ImVec2_c){0, space / 4});
                if (slopes->n && slopes->m[i].n) {
                    ui_math(&slopes->m[i]);
                    continue;
                }
                char head[2 * PE_NAME_CAP + 16];
                snprintf(head, sizeof head, "d %s / d %s", pe_equation_name(m, e), m->sym[m->param_sym[k]].name);
                ui_text(UI_ACCENT, head);
                igPushFont(ui_font_mono, 0);
                ui_text(UI_TEXT, text);
                igPopFont();
            }
            igUnindent(2 * igGetFontSize());
            igDummy((ImVec2_c){0, space / 4});
        }
    }
    igEndChild();
}

bool pe_plots_busy(void) { return working; }

/* In the order of their names below. */
static void one_plot(PeSession *s, PeView *v, int i) {
    const Tab tab = (Tab)(TAB_FIT + i);
    const char *load = tab == TAB_COMPARE ? "Load data to compare fits of it here." : "Load data to see it here.";
    const char *match = tab == TAB_COMPARE ? "Fits are compared here once the data match the model." : "Plots appear here once the data match the model.";
    if (tab > TAB_COMPARE + 1) derivatives_tab(v);
    else if (tab > TAB_COMPARE) bootstrap_tab(s, v);
    else if (!v->data) ui_text(UI_DIM, v->table->ncol ? match : load);
    else if (tab == TAB_COMPARE) compare_tab(s, v);
    else if (tab == TAB_RESIDUALS) residuals_tab(v);
    else if (tab == TAB_SENSITIVITY) sensitivity_tab(v);
    else curves_tab(s, v, tab);
}

void pe_plots_draw(PeSession *s) {
    PeView v;
    working = false;
    pe_session_view(s, &v);
    if (!v.model) {
        ui_text(UI_DIM, "Plots appear here once the model is valid.");
        return;
    }
    static const char *const names[] = {"Fit", "Equations", "Residuals", "Sensitivity", "Compare", "Bootstrap", "Derivatives"};
    if (ui_compact()) { /* seven tabs do not fit side by side */
        static int at;
        igSetNextItemWidth(-1);
        igCombo_Str_arr("##which plot", &at, names, ARRAY_LEN(names), ARRAY_LEN(names));
        one_plot(s, &v, at);
        return;
    }
    if (!igBeginTabBar("tabs", 0)) return;
    for (int i = 0; i < ARRAY_LEN(names); i++) {
        if (!igBeginTabItem(names[i], NULL, 0)) continue;
        one_plot(s, &v, i);
        igEndTabItem();
    }
    igEndTabBar();
}
