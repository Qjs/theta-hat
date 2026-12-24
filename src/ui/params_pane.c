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
    igInputTextWithHint("##number", needed ? "needed" : f == FIELD_START ? "mean of the data" : "none", text, sizeof text, ImGuiInputTextFlags_AutoSelectAll, NULL, NULL);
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

enum { COLUMNS = 6 };

/* Columns between thin rules, with the plus-minus signs under each other. After a bootstrap its
 * answers stand beside those of the fit. */
static void results_report(const PeView *v) {
    const PeProblem p = {v->model, v->tape, v->data};
    const int n = pe_problem_nfree(&p);
    const bool sound = v->stats && v->stats->intervals_ok;
    const int columns = v->boot ? COLUMNS : sound ? 3 : 2;
    const f32 gap = (v->boot ? 1.4f : ui_compact() ? 1 : 2) * igGetFontSize();
    char level[40], again[40];
    snprintf(level, sizeof level, v->boot ? "%g%% CI" : "%g%% CI (lower, upper)", v->level * 100);
    snprintf(again, sizeof again, "%g%% CI", v->level * 100);
    const char *const titles[COLUMNS] = {"Parameter", sound ? "Estimate ± SE" : "Value reached", level, "Corrected ± SE", again, "Width change"};
    f32 value[COLUMNS] = {0}, width[COLUMNS], x[COLUMNS]; /* value: the part before a plus-minus sign */
    for (int pass = 0; pass < 2; pass++) {
        f32 rest[COLUMNS] = {0};
        if (pass == 1) {
            const f32 left = igGetCursorScreenPos().x, total = x[columns - 1] + width[columns - 1] - igGetCursorPosX();
            if (v->boot) {
                igDummy((ImVec2_c){1, igGetFontSize()});
                igSameLine(x[1], 0);
                igTextColored(ui_color(UI_DIM), "From the fit");
                igSameLine(x[3], 0);
                igTextColored(ui_color(UI_DIM), "From the bootstrap");
            }
            rule(left, total, 1.5f);
            for (int c = 0; c < columns; c++) {
                if (c) igSameLine(x[c], 0);
                igTextUnformatted(titles[c], NULL);
            }
            rule(left, total, 1);
        }
        for (int i = 0; i <= n; i++) { /* the last: the scatter, where the objective estimates it */
            PeReportRow r;
            PeReportBoot b = {"-", "-", "-"};
            if (i < n) pe_report_row(v, i, &r);
            else if (!pe_report_scatter_row(v, &r)) break;
            if (v->boot && i < n) pe_report_boot_row(v, i, &b);
            const char *const cells[COLUMNS] = {r.label, r.estimate, r.interval, b.estimate, b.interval, b.change};
            for (int c = 0; c < columns; c++) {
                const bool lined_up = c == 1 || c == 3;
                const char *sign = lined_up ? strstr(cells[c], " ±") : NULL;
                const f32 before = lined_up ? width_of(cells[c], sign) : 0;
                if (pass == 0) {
                    value[c] = MAX(value[c], before);
                    rest[c] = MAX(rest[c], lined_up ? sign ? width_of(sign, NULL) : 0 : width_of(cells[c], NULL));
                } else {
                    if (c) igSameLine(x[c] + value[c] - before, 0);
                    igTextUnformatted(cells[c], NULL);
                }
            }
        }
        f32 at = igGetCursorPosX();
        for (int c = 0; c < columns && pass == 0; c++) {
            width[c] = MAX(value[c] + rest[c], width_of(titles[c], NULL));
            x[c] = at;
            at += width[c] + gap;
        }
    }
    rule(igGetCursorScreenPos().x, x[columns - 1] + width[columns - 1] - igGetCursorPosX(), 1.5f);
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
    const bool compact = ui_compact(); /* then the columns share the width */
    if (!igBeginTable("parameters", 4, ImGuiTableFlags_BordersInnerH | (compact ? 0 : ImGuiTableFlags_ScrollX) | ImGuiTableFlags_ScrollY,
                      (ImVec2_c){0, MAX(room, 80)}, 0))
        return changed;
    static const char *const titles[] = {"Parameter", "Start", "Lower bound", "Upper bound"};
    static const f32 widths[] = {8, 7, 7, 7};
    for (int c = 0; c < 4; c++) igTableSetupColumn(titles[c], compact ? ImGuiTableColumnFlags_WidthStretch : ImGuiTableColumnFlags_WidthFixed, compact ? 1 : widths[c] * em, 0);
    igTableSetupScrollFreeze(compact ? 0 : 1, 1);
    igTableNextRow(ImGuiTableRowFlags_Headers, 0);
    for (int c = 0; c < 4; c++)
        if (igTableSetColumnIndex(c)) igTextUnformatted(titles[c], NULL);
    igPushStyleColor_Vec4(ImGuiCol_FrameBg, (ImVec4_c){0, 0, 0, 0});
    igPushStyleVar_Float(ImGuiStyleVar_FrameBorderSize, 0);
    igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, ui_cell_padding());
    for (int k = 0; k < pe_session_nparam(s); k++) {
        PeParamRow *row = pe_session_param(s, k);
        igPushID_Int(k);
        igTableNextRow(0, 0);
        if (igTableSetColumnIndex(0)) {
            igAlignTextToFramePadding();
            igTextUnformatted(row->name, NULL);
            if (row->per_run) {
                if (!compact) ui_same_line();
                igTextColored(ui_color(UI_DIM), "per run");
            }
        }
        if (igTableSetColumnIndex(1) && number_field(row->name, FIELD_START, &row->start, !isfinite(pe_session_start(s, k)))) changed = true;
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
