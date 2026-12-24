#include "plot/spread.h"
#include "core/plotdata.h"
#include "report.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CURVE = 240 };

static struct {
    u32 version;
    int eq;
    bool ready, ok;
    PeHistogram h;
    int n, points;
    bool smooth;
    f64 from, to, top, x[CURVE], y[PE_MOST_COMPARED][CURVE];
} plot;

static int ascending(const void *a, const void *b) {
    const f64 x = *(const f64 *)a, y = *(const f64 *)b;
    return (x > y) - (x < y);
}

static void work_out(const PeView *v, int eq) {
    const PeDataset *d = v->data;
    const PeModel *m = v->model;
    plot.version = v->version;
    plot.eq = eq;
    plot.ready = true;
    plot.ok = false;
    plot.n = 0;
    f64 *y = malloc((size_t)d->nobs * sizeof *y);
    if (!y) return;
    for (int i = 0; i < d->nobs; i++)
        if (d->obs_eq[i] == eq) y[plot.n++] = d->obs_y[i];
    qsort(y, (size_t)plot.n, sizeof *y, ascending);
    plot.ok = pe_histogram(y, plot.n, &plot.h);
    free(y);
    if (!plot.ok) return;
    const f64 wide = plot.h.bins * plot.h.width;
    plot.from = plot.h.from - 0.12 * wide;
    plot.to = plot.h.from + 1.12 * wide;
    plot.top = plot.h.most;
    const int column = m->sym[m->eq_sym[eq]].column;
    /* A plain sample gets a smooth density. For a curve that would be one narrow peak for each
     * measurement, so there each fit gets its expected number in every bar. */
    plot.smooth = true;
    for (int i = 0; i < v->compared->n; i++) plot.smooth = plot.smooth && pe_compare_is_sample(v->compared, i, column);
    plot.points = plot.smooth ? CURVE : plot.h.bins + 1;
    for (int k = 0; k < plot.points; k++) {
        plot.x[k] = plot.smooth ? plot.from + (plot.to - plot.from) * k / (CURVE - 1) : plot.h.from + k * plot.h.width;
        for (int i = 0; i < v->compared->n; i++) {
            if (plot.smooth) plot.y[i][k] = pe_compare_density(v->compared, i, column, plot.x[k]) * plot.h.width * plot.n;
            else if (k < plot.h.bins) plot.y[i][k] = pe_compare_expected(v->compared, i, column, plot.x[k], plot.x[k] + plot.h.width);
            else plot.y[i][k] = plot.y[i][k - 1]; /* so that the last step has a width */
            if (isfinite(plot.y[i][k])) plot.top = fmax(plot.top, fmin(plot.y[i][k], 2.0 * plot.h.most)); /* a density may rise without end */
        }
    }
}

static ImPlotSpec_c style(ImVec4_c color, f32 weight) {
    static ImPlotSpec *defaults;
    if (!defaults) defaults = ImPlotSpec_ImPlotSpec();
    ImPlotSpec_c s = *defaults;
    s.LineColor = s.FillColor = color;
    s.LineWeight = weight;
    return s;
}

static void details(const PeView *v) {
    if (!ImPlot_IsPlotHovered() || !igBeginTooltip()) return;
    const PeHistogram *h = &plot.h;
    const f64 x = ImPlot_GetPlotMousePos(IMPLOT_AUTO, IMPLOT_AUTO).x, at = floor((x - h->from) / h->width);
    char text[160];
    if (at >= 0 && at < h->bins) {
        const f64 from = h->from + at * h->width;
        snprintf(text, sizeof text, "%d of %d measurements from %.5g to %.5g", h->count[(int)at], plot.n, from, from + h->width);
        igTextUnformatted(text, NULL);
    }
    const f64 where = plot.smooth ? floor((x - plot.from) / (plot.to - plot.from) * (CURVE - 1) + 0.5) : at;
    for (int i = 0; i < v->compared->n && where >= 0 && where < plot.points - !plot.smooth; i++) {
        const PeCompared *f = &v->compared->fit[i];
        igTextColored(ui_series_color(f->id), "%c", 'A' + f->id);
        ui_same_line();
        igText("expects %.1f in a bar here", plot.y[i][(int)where]);
    }
    igEndTooltip();
}

void pe_spread_draw(const PeView *v, int eq) {
    if (!plot.ready || plot.version != v->version || plot.eq != eq) work_out(v, eq);
    if (!plot.ok) {
        ui_text(UI_DIM, plot.n < 2 ? "A histogram needs at least two measurements." : "Every measurement is the same, so there is no spread to show.");
        return;
    }
    char text[160];
    if (plot.h.outside) {
        snprintf(text, sizeof text, "%d measurement%s too far away to show.", plot.h.outside, plot.h.outside == 1 ? " is" : "s are");
        ui_text(UI_WARN, text);
    }
    const f32 room = igGetContentRegionAvail().y;
    ImPlot_SetNextAxesLimits(plot.from, plot.to, 0, plot.top * 1.08, ImPlotCond_Always);
    if (!ImPlot_BeginPlot("##spread", (ImVec2_c){-1, fmaxf(room, 160)}, ImPlotFlags_NoTitle | ImPlotFlags_NoMouseText | ImPlotFlags_NoInputs)) return;
    ImPlot_SetupAxes(pe_equation_name(v->model, eq), "Count", ImPlotAxisFlags_NoGridLines, 0);
    ImPlot_SetupLegend(ImPlotLocation_NorthEast, 0);
    f64 middle[PE_MOST_BINS], count[PE_MOST_BINS];
    for (int k = 0; k < plot.h.bins; k++) {
        middle[k] = plot.h.from + (k + 0.5) * plot.h.width;
        count[k] = plot.h.count[k];
    }
    ImPlotSpec_c bars = style(ui_color(UI_DIM), 1);
    bars.FillColor.w = 0.35f;
    bars.LineColor = ui_color(UI_FIELD); /* a thin gap between bars */
    ImPlot_PlotBars_doublePtrdoublePtr("Measured", middle, count, plot.h.bins, plot.h.width, bars);
    for (int i = 0; i < v->compared->n; i++) {
        const PeCompared *f = &v->compared->fit[i];
        bool objectives = false, equations = false; /* name what tells the fits apart */
        for (int k = 1; k < v->compared->n; k++) {
            objectives = objectives || strcmp(pe_report_objective(&v->compared->fit[k]), pe_report_objective(&v->compared->fit[0]));
            equations = equations || strcmp(v->compared->fit[k].equation, v->compared->fit[0].equation) != 0;
        }
        const char *const objective = objectives || !equations ? pe_report_objective(f) : "";
        const bool both = objectives && equations;
        snprintf(text, sizeof text, "%c  %s%s%.28s%s", 'A' + f->id, objective, both ? ", " : "", equations ? f->equation : "",
                 equations && strlen(f->equation) > 28 ? "..." : "");
        const ImPlotSpec_c line = style(ui_series_color(f->id), i ? 2 : 3);
        if (plot.smooth) ImPlot_PlotLine_doublePtrdoublePtr(text, plot.x, plot.y[i], plot.points, line);
        else ImPlot_PlotStairs_doublePtrdoublePtr(text, plot.x, plot.y[i], plot.points, line);
    }
    details(v);
    ImPlot_EndPlot();
}
