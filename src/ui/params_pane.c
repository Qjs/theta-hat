#include "ui/params_pane.h"
#include "platform/files.h"
#include "q_util.h"
#include "report.h"
#include "ui/theme.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char refused[200]; /* why the last typed value was not taken */

typedef enum { FIELD_START, FIELD_LOWER, FIELD_UPPER } Field;

/* An editable number that may be blank. True when it changed. */
static bool number_field(const char *param, Field f, f64 *v, bool needed) {
    static const char *const names[] = {"start value", "lower bound", "upper bound"};
    const f64 blank = f == FIELD_START ? NAN : f == FIELD_LOWER ? -INFINITY : INFINITY;
    char text[64] = "";
    if (isfinite(*v)) snprintf(text, sizeof text, "%.10g", *v);
    igPushID_Int((int)f);
    igSetNextItemWidth(-1);
    igInputTextWithHint("##number", needed ? "needed" : "none", text, sizeof text, ImGuiInputTextFlags_AutoSelectAll, NULL, NULL);
    const bool done = igIsItemDeactivatedAfterEdit();
    if (needed && !isfinite(*v)) {
        const ImVec2_c a = igGetItemRectMin(), b = igGetItemRectMax();
        ImDrawList_AddRect(igGetWindowDrawList(), a, b, ui_color32(UI_WARN), 0, 1.5f, 0);
    }
    igPopID();
    if (!done) return false;
    f64 value = blank;
    const PeCellKind kind = pe_cell_parse(text, false, &value);
    if (kind == PE_CELL_BLANK) value = blank;
    else if (kind != PE_CELL_NUM) {
        snprintf(refused, sizeof refused, "\"%.40s\" is not a number, so the %s of %.60s was not changed.", text, names[f], param);
        return false;
    }
    refused[0] = 0;
    if (value == *v || (isnan(value) && isnan(*v))) return false;
    *v = value;
    return true;
}

/* ---- results: a report to read, not cells to edit ---- */

static f32 width_of(const char *a, const char *b) { return igCalcTextSize(a, b, false, -1).x; }

static f32 button_width(const char *label) { return width_of(label, NULL) + 2 * igGetStyle()->FramePadding.x; }

static void rule(f32 x, f32 width, f32 thick) {
    const f32 y = igGetCursorScreenPos().y;
    ImDrawList_AddLine(igGetWindowDrawList(), (ImVec2_c){x, y}, (ImVec2_c){x + width, y}, ui_color32(UI_DIM), thick, 0);
    igDummy((ImVec2_c){width, 1});
}

/* Three columns between thin rules, with the plus-minus signs under each other. */
static void results_report(const PeView *v) {
    const PeProblem p = {v->model, v->tape, v->data};
    const int n = pe_problem_nfree(&p);
    const bool sound = v->stats && v->stats->intervals_ok;
    const f32 gap = 2 * igGetFontSize();
    char level[40];
    snprintf(level, sizeof level, "%g%% CI (lower, upper)", v->level * 100);
    const char *const titles[] = {"Parameter", sound ? "Estimate ± SE" : "Value reached", sound ? level : ""};
    PeReportRow r;
    f32 names = width_of(titles[0], NULL), value = 0, error = 0, interval = width_of(titles[2], NULL);
    for (int i = 0; i < n; i++) {
        pe_report_row(v, i, &r);
        const char *sign = strstr(r.estimate, " ±");
        names = MAX(names, width_of(r.label, NULL));
        value = MAX(value, width_of(r.estimate, sign));
        if (sign) error = MAX(error, width_of(sign, NULL));
        interval = MAX(interval, width_of(r.interval, NULL));
    }
    const f32 x = igGetCursorPosX(), middle = x + names + gap, last = middle + MAX(value + error, width_of(titles[1], NULL)) + gap;
    const f32 left = igGetCursorScreenPos().x, width = last + interval - x;
    rule(left, width, 1.5f);
    igTextUnformatted(titles[0], NULL);
    igSameLine(middle, 0);
    igTextUnformatted(titles[1], NULL);
    igSameLine(last, 0);
    igTextUnformatted(titles[2], NULL);
    rule(left, width, 1);
    for (int i = 0; i < n; i++) {
        pe_report_row(v, i, &r);
        const char *sign = strstr(r.estimate, " ±");
        igTextUnformatted(r.label, NULL);
        igSameLine(middle + value - width_of(r.estimate, sign), 0);
        igTextUnformatted(r.estimate, NULL);
        igSameLine(last, 0);
        igTextUnformatted(r.interval, NULL);
    }
    rule(left, width, 1.5f);
}

static void save_or_copy(const PeSession *s, bool copy) {
    char *text = pe_report(s, true, INT_MAX);
    if (text && copy) igSetClipboardText(text);
    else if (text) pe_files_save("results.txt", text);
    free(text);
}

static void results_tab(const PeView *v) {
    if (!v->params) {
        ui_text(UI_DIM, "The fitted parameters appear here after a fit.");
        return;
    }
    if (!(v->stats && v->stats->intervals_ok)) {
        char why[400];
        snprintf(why, sizeof why, "Do not rely on these values. No intervals: %s",
                 v->stats && v->stats->why_not[0] ? v->stats->why_not : "the fit did not finish.");
        ui_text(UI_WARN, why);
    }
    if (igBeginChild_Str("report", (ImVec2_c){0, 0}, 0, ImGuiWindowFlags_HorizontalScrollbar)) {
        const ImGuiStyle *style = igGetStyle();
        igPushStyleVar_Vec2(ImGuiStyleVar_ItemSpacing, (ImVec2_c){style->ItemSpacing.x, style->ItemSpacing.y / 2});
        results_report(v);
        igPopStyleVar(1);
    }
    igEndChild();
}

/* ---- starts and bounds: what the user sets ---- */

static void use_estimates(PeSession *s, const PeView *v) {
    const PeProblem p = {v->model, v->tape, v->data};
    for (int k = 0; k < pe_session_nparam(s); k++) {
        PeParamRow *row = pe_session_param(s, k);
        const PeSymbol *y = pe_model_find(v->model, row->name);
        f64 sum = 0;
        const int copies = row->per_run ? v->data->nrun : 1; /* runs share one start: their mean */
        for (int r = 0; r < copies; r++) sum += v->params[pe_problem_free_index(&p, y->slot, r)];
        row->start = sum / copies;
    }
    pe_session_params_changed(s, false);
}

static bool starts_tab(PeSession *s) {
    bool changed = false, bounds = false;
    if (refused[0]) ui_text(UI_ERROR, refused);
    const f32 room = igGetContentRegionAvail().y, em = igGetFontSize();
    if (!igBeginTable("parameters", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY,
                      (ImVec2_c){0, MAX(room, 80)}, 0))
        return changed;
    static const char *const titles[] = {"Parameter", "Start", "Lower bound", "Upper bound"};
    static const f32 widths[] = {8, 7, 7, 7};
    for (int c = 0; c < 4; c++) igTableSetupColumn(titles[c], ImGuiTableColumnFlags_WidthFixed, widths[c] * em, 0);
    igTableSetupScrollFreeze(1, 1);
    igTableNextRow(ImGuiTableRowFlags_Headers, 0);
    for (int c = 0; c < 4; c++)
        if (igTableSetColumnIndex(c)) igTextUnformatted(titles[c], NULL);
    igPushStyleColor_Vec4(ImGuiCol_FrameBg, (ImVec4_c){0, 0, 0, 0});
    igPushStyleVar_Float(ImGuiStyleVar_FrameBorderSize, 0);
    igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2_c){2, 2});
    for (int k = 0; k < pe_session_nparam(s); k++) {
        PeParamRow *row = pe_session_param(s, k);
        igPushID_Int(k);
        igTableNextRow(0, 0);
        if (igTableSetColumnIndex(0)) {
            igAlignTextToFramePadding();
            igTextUnformatted(row->name, NULL);
            if (row->per_run) {
                ui_same_line();
                igTextColored(ui_color(UI_DIM), "per run");
            }
        }
        if (igTableSetColumnIndex(1) && number_field(row->name, FIELD_START, &row->start, true)) changed = true;
        if (igTableSetColumnIndex(2) && number_field(row->name, FIELD_LOWER, &row->lo, false)) changed = bounds = true;
        if (igTableSetColumnIndex(3) && number_field(row->name, FIELD_UPPER, &row->hi, false)) changed = bounds = true;
        igPopID();
    }
    igPopStyleVar(2);
    igPopStyleColor(1);
    igEndTable();
    if (changed) pe_session_params_changed(s, bounds); /* last: it replaces the rows */
    return changed;
}

bool pe_params_pane_draw(PeSession *s) {
    static bool had_results; /* a new result comes to the front, and leaves when it goes */
    PeView v;
    pe_session_view(s, &v);
    if (!pe_session_nparam(s)) {
        had_results = false;
        ui_text(UI_DIM, "The parameters in your model appear here.");
        return false;
    }
    const bool results = v.params != NULL, turned = results != had_results;
    had_results = results;
    bool changed = false;
    int front = 0;
    const ImVec2_c at = igGetCursorScreenPos();
    const f32 right = at.x + igGetContentRegionAvail().x, space = igGetStyle()->ItemSpacing.x;
    const f32 saving = button_width("Copy results") + space + button_width("Save results"), using = button_width("Use estimates as starts");
    /* The buttons sit at the end of the row of tabs, or on a row above it in a narrow pane. */
    const bool narrow = right - at.x < button_width("Starts and bounds") + button_width("Results") + MAX(saving, using) + 3 * space;
    if (results && narrow) igDummy((ImVec2_c){1, igGetFrameHeight()});
    if (!igBeginTabBar("tabs", 0)) return false;
    if (igBeginTabItem("Starts and bounds", NULL, turned && !results ? ImGuiTabItemFlags_SetSelected : 0)) {
        changed = starts_tab(s);
        front = 1;
        pe_session_view(s, &v); /* an edit removes old results */
        igEndTabItem();
    }
    if (igBeginTabItem("Results", NULL, turned && results ? ImGuiTabItemFlags_SetSelected : 0)) {
        results_tab(&v);
        front = 2;
        igEndTabItem();
    }
    igEndTabBar();
    if (!v.params) return changed;
    if (front == 1) {
        igSetCursorScreenPos((ImVec2_c){narrow ? at.x : right - using, at.y});
        if (igButton("Use estimates as starts", (ImVec2_c){0, 0})) {
            use_estimates(s, &v);
            refused[0] = 0;
            changed = true;
        }
    } else if (front == 2) {
        igSetCursorScreenPos((ImVec2_c){narrow ? at.x : right - saving, at.y});
        if (igButton("Copy results", (ImVec2_c){0, 0})) save_or_copy(s, true);
        ui_same_line();
        if (igButton("Save results", (ImVec2_c){0, 0})) save_or_copy(s, false);
    }
    return changed;
}
