#include "plot/refits.h"
#include "core/plotdata.h"
#include "q_util.h"
#include "report.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>

enum { CURVE = 120 };

static ImPlotSpec_c style(ImVec4_c color, f32 weight) {
    static ImPlotSpec *defaults;
    if (!defaults) defaults = ImPlotSpec_ImPlotSpec();
    ImPlotSpec_c s = *defaults;
    s.LineColor = s.FillColor = color;
    s.LineWeight = weight;
    return s;
}

/* A few round numbers, away from the ends so that no label is cut off. */
static void round_ticks(f64 from, f64 to) {
    const f64 rough = (to - from) / 4, power = pow(10, floor(log10(rough))), lead = rough / power;
    const f64 step = power * (lead < 1.5 ? 1 : lead < 3.5 ? 2 : lead < 7.5 ? 5 : 10), edge = 0.08 * (to - from);
    f64 at[12];
    int n = 0;
    for (f64 k = ceil((from + edge) / step); k * step <= to - edge && n < ARRAY_LEN(at); k++) at[n++] = k * step;
    if (n) ImPlot_SetupAxisTicks_doublePtr(ImAxis_X1, at, n, NULL, false);
}

static void details(const PeView *v, const PeHistogram *h, int i) {
    if (!ImPlot_IsPlotHovered() || !igBeginTooltip()) return;
    const f64 x = ImPlot_GetPlotMousePos(IMPLOT_AUTO, IMPLOT_AUTO).x, at = floor((x - h->from) / h->width);
    char text[160];
    if (at >= 0 && at < h->bins) {
        snprintf(text, sizeof text, "%d of %d refits from %.5g to %.5g", h->count[(int)at], v->boot->count[i], h->from + at * h->width,
                 h->from + (at + 1) * h->width);
        igTextUnformatted(text, NULL);
    }
    if (h->outside) {
        snprintf(text, sizeof text, "%d refit%s too far away to show", h->outside, h->outside == 1 ? " is" : "s are");
        igTextUnformatted(text, NULL);
    }
    igEndTooltip();
}

static void one(const PeView *v, int i, f32 width, f32 height) {
    const PeBootResult *b = v->boot;
    PeReportRow row;
    PeHistogram h;
    pe_report_row(v, i, &row);
    if (!igBeginChild_Str("refits", (ImVec2_c){width, height}, 0, ImGuiWindowFlags_NoScrollbar)) {
        igEndChild();
        return;
    }
    igPushFont(ui_font_title, 0);
    igTextUnformatted(row.label, NULL);
    igPopFont();
    if (isnan(b->se[i]) || !pe_histogram(b->values + (size_t)i * (size_t)b->refits, b->count[i], &h)) {
        ui_text(UI_DIM, isnan(b->se[i]) ? "Drawing whole runs says nothing about the value of one run." : "Every refit gave the same value.");
        igEndChild();
        return;
    }
    const f64 se = v->stats->se[i], edge = h.width / 2,
              from = fmin(fmin(h.from, b->lo[i] - edge), v->params[i] - 3.2 * se),
              to = fmax(fmax(h.from + h.bins * h.width, b->hi[i] + edge), v->params[i] + 3.2 * se);
    f64 x[CURVE], y[CURVE], middle[PE_MOST_BINS], count[PE_MOST_BINS], top = h.most;
    for (int k = 0; k < CURVE; k++) {
        x[k] = from + (to - from) * k / (CURVE - 1);
        const f64 z = (x[k] - v->params[i]) / se;
        y[k] = exp(-z * z / 2) / (se * sqrt(2 * 3.14159265358979323846)) * h.width * b->count[i];
        top = fmax(top, y[k]);
    }
    for (int k = 0; k < h.bins; k++) {
        middle[k] = h.from + (k + 0.5) * h.width;
        count[k] = h.count[k];
    }
    ImPlot_SetNextAxesLimits(from, to, 0, top * 1.08, ImPlotCond_Always);
    if (ImPlot_BeginPlot("##refits", (ImVec2_c){-1, -1}, ImPlotFlags_NoTitle | ImPlotFlags_NoLegend | ImPlotFlags_NoMouseText | ImPlotFlags_NoInputs)) {
        ImPlot_SetupAxes(NULL, NULL, ImPlotAxisFlags_NoGridLines, ImPlotAxisFlags_NoDecorations);
        round_ticks(from, to);
        ImPlotSpec_c bars = style(ui_series_color(0), 1);
        bars.FillColor.w = 0.55f;
        bars.LineColor = ui_color(UI_FIELD); /* a thin gap between bars */
        ImPlot_PlotBars_doublePtrdoublePtr("refits", middle, count, h.bins, h.width, bars);
        ImPlot_PlotLine_doublePtrdoublePtr("fit", x, y, CURVE, style(ui_series_color(1), 2));
        const f64 limits[] = {b->lo[i], b->hi[i]};
        ImPlot_PlotInfLines_doublePtr("limits", limits, 2, style(ui_series_color(0), 2));
        ImPlot_PlotInfLines_doublePtr("estimate", &v->params[i], 1, style(ui_color(UI_TEXT), 1.5f));
        details(v, &h, i);
        ImPlot_EndPlot();
    }
    igEndChild();
}

static void key(ImVec4_c color, const char *text) {
    const ImVec2_c at = igGetCursorScreenPos();
    const f32 size = igGetFontSize(), y = at.y + size * 0.55f;
    ImDrawList_AddRectFilled(igGetWindowDrawList(), (ImVec2_c){at.x, y - 1.5f}, (ImVec2_c){at.x + size, y + 1.5f}, igGetColorU32_Vec4(color), 0, 0);
    igDummy((ImVec2_c){size, size});
    igSameLine(0, 5);
    igTextColored(ui_color(UI_DIM), "%s", text);
}

void pe_refits_draw(const PeView *v) {
    char limits[80];
    snprintf(limits, sizeof limits, "Refits and their %g%% limits", v->level * 100);
    key(ui_series_color(0), limits);
    ui_flow(12 * igGetFontSize(), 16);
    key(ui_series_color(1), "Spread the fit assumes");
    ui_flow(6 * igGetFontSize(), 16);
    key(ui_color(UI_TEXT), "Estimate");
    const bool own = !ui_compact(); /* a small pane scrolls as a whole */
    if (own && !igBeginChild_Str("histograms", (ImVec2_c){0, 0}, 0, 0)) {
        igEndChild();
        return;
    }
    const int n = v->boot->nfree, columns = MIN(n, own ? 3 : igGetContentRegionAvail().x > 560 ? 3 : 2), rows = (n + columns - 1) / columns;
    const ImVec2_c space = igGetStyle()->ItemSpacing;
    const f32 width = floorf((igGetContentRegionAvail().x - space.x * (f32)(columns - 1)) / (f32)columns);
    const f32 share = floorf((igGetContentRegionAvail().y - space.y * (f32)(rows - 1)) / (f32)rows), height = fmaxf(share, 10 * igGetFontSize());
    ImPlot_PushStyleVar_Vec2(ImPlotStyleVar_PlotMinSize, (ImVec2_c){40, 40}); /* the default is taller than a small one here */
    for (int i = 0; i < n; i++) {
        if (i % columns) ui_same_line();
        igPushID_Int(i);
        one(v, i, width, height);
        igPopID();
    }
    ImPlot_PopStyleVar(1);
    if (own) igEndChild();
}
