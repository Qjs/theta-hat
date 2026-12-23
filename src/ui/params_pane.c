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

static void cell_number(int column, f64 v, const char *format) {
    char text[40];
    if (!igTableSetColumnIndex(column)) return;
    if (isfinite(v)) snprintf(text, sizeof text, format, v);
    igTextUnformatted(isfinite(v) ? text : "-", NULL);
}

static void estimate(const PeView *v, int i) {
    cell_number(4, v->params[i], "%.6g");
    if (!v->stats || !v->stats->intervals_ok) return;
    cell_number(5, v->stats->se[i], "%.3g");
    if (!igTableSetColumnIndex(6)) return;
    char text[80];
    snprintf(text, sizeof text, "%.6g to %.6g", v->stats->lo[i], v->stats->hi[i]);
    igTextUnformatted(text, NULL);
}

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

bool pe_params_pane_draw(PeSession *s) {
    PeView v;
    pe_session_view(s, &v);
    const int n = pe_session_nparam(s);
    if (!n) {
        ui_text(UI_DIM, "The parameters in your model appear here.");
        return false;
    }
    bool changed = false, bounds = false;
    igBeginDisabled(!v.params);
    if (igButton("Use estimates as starts", (ImVec2_c){0, 0})) {
        use_estimates(s, &v);
        refused[0] = 0;
        changed = true;
        pe_session_view(s, &v);
    }
    ui_same_line();
    if (igButton("Save results", (ImVec2_c){0, 0})) {
        char *text = pe_report(s, true, INT_MAX);
        if (text) pe_files_save("results.txt", text);
        free(text);
    }
    ui_same_line();
    if (igButton("Copy results", (ImVec2_c){0, 0})) {
        char *text = pe_report(s, true, INT_MAX);
        if (text) igSetClipboardText(text);
        free(text);
    }
    igEndDisabled();
    if (refused[0]) ui_text(UI_ERROR, refused);
    if (v.params && !(v.stats && v.stats->intervals_ok)) {
        char why[360];
        snprintf(why, sizeof why, "No intervals: %s", v.stats && v.stats->why_not[0] ? v.stats->why_not : "the fit did not finish.");
        ui_text(UI_WARN, why);
    }
    const f32 room = igGetContentRegionAvail().y, em = igGetFontSize();
    if (!igBeginTable("parameters", 7, ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                      (ImVec2_c){0, MAX(room, 80)}, 0))
        return changed;
    char interval[40];
    snprintf(interval, sizeof interval, "%g%% interval", v.level * 100);
    const char *const titles[] = {"Name", "Start", "Lower", "Upper", "Estimate", "Std. error", interval};
    static const f32 widths[] = {5.5f, 5, 4.5f, 4.5f, 5.5f, 4.5f, 10.5f};
    for (int c = 0; c < 7; c++) igTableSetupColumn(titles[c], ImGuiTableColumnFlags_WidthFixed, widths[c] * em, 0);
    igTableSetupScrollFreeze(1, 1);
    igTableNextRow(ImGuiTableRowFlags_Headers, 0);
    for (int c = 0; c < 7; c++)
        if (igTableSetColumnIndex(c)) igTextUnformatted(titles[c], NULL);
    const bool results = v.params != NULL;
    const PeProblem p = {v.model, v.tape, v.data};
    igPushStyleColor_Vec4(ImGuiCol_FrameBg, (ImVec4_c){0, 0, 0, 0});
    igPushStyleVar_Float(ImGuiStyleVar_FrameBorderSize, 0);
    igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2_c){2, 2});
    for (int k = 0; k < n; k++) {
        PeParamRow *row = pe_session_param(s, k);
        const PeSymbol *y = results ? pe_model_find(v.model, row->name) : NULL;
        igPushID_Int(k);
        igTableNextRow(0, 0);
        if (igTableSetColumnIndex(0)) {
            igAlignTextToFramePadding();
            igTextUnformatted(row->name, NULL);
        }
        if (igTableSetColumnIndex(1) && number_field(row->name, FIELD_START, &row->start, true)) changed = true;
        if (igTableSetColumnIndex(2) && number_field(row->name, FIELD_LOWER, &row->lo, false)) changed = bounds = true;
        if (igTableSetColumnIndex(3) && number_field(row->name, FIELD_UPPER, &row->hi, false)) changed = bounds = true;
        if (y && !row->per_run) estimate(&v, pe_problem_free_index(&p, y->slot, 0));
        if (row->per_run && !y && igTableSetColumnIndex(4)) ui_text(UI_DIM, "per run");
        for (int r = 0; y && row->per_run && r < v.data->nrun; r++) {
            igTableNextRow(0, 0);
            if (igTableSetColumnIndex(0)) {
                igIndent(em);
                igTextUnformatted(v.data->run_names[r], NULL);
                igUnindent(em);
            }
            estimate(&v, pe_problem_free_index(&p, y->slot, r));
        }
        igPopID();
    }
    igPopStyleVar(2);
    igPopStyleColor(1);
    igEndTable();
    if (changed) pe_session_params_changed(s, bounds); /* last: it replaces what v points to */
    return changed;
}
