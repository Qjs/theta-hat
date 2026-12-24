#include "ui/data_pane.h"
#include "platform/files.h"
#include "ui/app.h"
#include "ui/help.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EDIT_CAP = 512 };

static int edit_row = -1, edit_col = -1;
static char edit_text[EDIT_CAP], done_text[EDIT_CAP];
static int show_row = -1, show_col = -1; /* scroll here */
static int mark_row = -1, mark_col = -1; /* and keep this one marked */

void pe_data_pane_show(int row, int col) {
    show_row = mark_row = row - 1;
    show_col = mark_col = col - 1;
    pe_app_show(PE_PANE_DATA);
}

static void save_template(PeSession *s) {
    char *csv = pe_session_template_csv(s);
    if (csv) pe_files_save("template.csv", csv);
    free(csv);
}

/* The columns the model needs, by reading its template. */
static bool template_table(PeSession *s, PeRawTable *raw) {
    char *csv = pe_session_template_csv(s);
    PeDiags d;
    pe_diag_clear(&d);
    const bool ok = csv && pe_csv_read(csv, strlen(csv), "template", &(PeCsvOptions){',', false, false}, raw, &d);
    free(csv);
    return ok;
}

static bool new_table(PeSession *s) {
    PeRawTable raw;
    if (!template_table(s, &raw)) return false;
    for (int c = 0; c < raw.ncol; c++) pe_session_add_column(s, raw.names[c]);
    pe_session_add_row(s);
    pe_raw_free(&raw);
    return true;
}

static bool empty_state(PeSession *s) {
    bool changed = false;
    igPushFont(ui_font_title, 18);
    igTextUnformatted("Load your data", NULL);
    igPopFont();
    ui_text(UI_TEXT, "Use one row per observation, with column names in the first row. Names in your model match these column names.");
    PeRawTable raw;
    if (template_table(s, &raw)) {
        if (igBeginTable("example", raw.ncol, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit, (ImVec2_c){0, 0}, 0)) {
            igTableNextRow(ImGuiTableRowFlags_Headers, 0);
            for (int c = 0; c < raw.ncol; c++)
                if (igTableSetColumnIndex(c)) igTextUnformatted(raw.names[c], NULL);
            for (int k = 0; k < raw.nrow; k++) {
                igTableNextRow(0, 0);
                for (int c = 0; c < raw.ncol; c++)
                    if (igTableSetColumnIndex(c)) igTextUnformatted(raw.pool + raw.cells[k * raw.ncol + c].text, NULL);
            }
            igEndTable();
        }
        pe_raw_free(&raw);
    }
    bool unclear = false;
    for (int i = 0; i < pe_session_nparam(s); i++) unclear = unclear || isnan(pe_session_param(s, i)->start);
    if (unclear) ui_text(UI_WARN, "This lists every name in your model. Leave out the ones you want to fit, or give them start values below.");
    ui_text(UI_DIM, ui_compact() ? "Open a CSV file, or type into a new table."
                                 : "Drop CSV files here, open them, paste cells from a spreadsheet, or type into a new table.");
    if (ui_primary_button("Open data")) pe_files_open();
    ui_flow_button("New table");
    if (igButton("New table", (ImVec2_c){0, 0})) changed = new_table(s);
    ui_flow_button("Save template");
    if (igButton("Save template", (ImVec2_c){0, 0})) save_template(s);
    igSetItemTooltip("%s", "A CSV file with the columns your model needs. Names with a start value count as parameters, all others as columns.");
    ui_flow_button("Data format");
    if (igButton("Data format", (ImVec2_c){0, 0})) pe_help_open("data-format");
    ui_flow_button("Examples");
    if (igButton("Examples", (ImVec2_c){0, 0})) igOpenPopup_Str("examples", 0);
    if (igBeginPopup("examples", 0)) {
        pe_app_example_items();
        igEndPopup();
    }
    return changed;
}

typedef enum { COL_UNUSED, COL_INPUT, COL_MEASURED, COL_RUN, COL_WEIGHT } ColumnUse;
static const char *const USE_TEXT[] = {"not used", "input", "measured", "run", "weight"};

static ColumnUse column_use(const PeView *v, int c) {
    if (!strcmp(v->table->names[c], "run")) return COL_RUN;
    if (!v->model) return COL_UNUSED;
    if (v->model->weight_column == c) return COL_WEIGHT;
    for (int i = 0; i < v->model->nsym; i++) {
        const PeSymbol *y = &v->model->sym[i];
        if (y->column != c) continue;
        if (y->role == PE_INPUT) return COL_INPUT;
        if (y->role == PE_EQUATION && y->is_output) return COL_MEASURED;
    }
    return COL_UNUSED;
}

static bool cell_is_bad(ColumnUse use, PeCellKind kind) {
    if (use == COL_UNUSED) return false;
    if (use == COL_RUN) return kind == PE_CELL_BLANK;
    return kind != PE_CELL_NUM && !(use == COL_MEASURED && kind == PE_CELL_BLANK);
}

static bool toolbar(PeSession *s, const PeView *v) {
    bool changed = false;
    if (igButton("Open data", (ImVec2_c){0, 0})) pe_files_open();
    ui_flow_button("Add row");
    if (igButton("Add row", (ImVec2_c){0, 0})) {
        const int row = pe_session_add_row(s);
        if (row >= 0) show_row = row, show_col = 0;
        changed = row >= 0;
    }
    ui_flow_button("Add column");
    static char name[PE_NAME_CAP];
    static bool refused;
    if (igButton("Add column", (ImVec2_c){0, 0})) {
        igOpenPopup_Str("add column", 0);
        name[0] = 0;
        refused = false;
    }
    if (igBeginPopup("add column", 0)) {
        if (igIsWindowAppearing()) igSetKeyboardFocusHere(0);
        igSetNextItemWidth(igGetFontSize() * 14);
        const bool enter = igInputTextWithHint("##name", "Column name", name, sizeof name, ImGuiInputTextFlags_EnterReturnsTrue, NULL, NULL);
        ui_same_line();
        if (igButton("Add", (ImVec2_c){0, 0}) || enter) {
            refused = !pe_session_add_column(s, name);
            changed = changed || !refused;
            if (!refused) igCloseCurrentPopup();
        }
        if (refused) ui_text(UI_ERROR, "Use a new name of letters, digits and underscores, starting with a letter.");
        igEndPopup();
    }
    ui_flow_button("Clear");
    if (igButton("Clear", (ImVec2_c){0, 0})) igOpenPopup_Str("clear", 0);
    if (igBeginPopup("clear", 0)) {
        igPushTextWrapPos(ui_fit_width(26));
        igTextUnformatted("Remove all data from the app? Your files are not changed.", NULL);
        igPopTextWrapPos();
        if (igButton("Remove data", (ImVec2_c){0, 0})) {
            pe_session_clear_table(s);
            changed = true;
            igCloseCurrentPopup();
        }
        ui_same_line();
        if (igButton("Keep it", (ImVec2_c){0, 0})) igCloseCurrentPopup();
        igEndPopup();
    }
    ui_flow_button("Data format");
    if (igButton("Data format", (ImVec2_c){0, 0})) pe_help_open("data-format");
    if (!changed) {
        char line[80];
        snprintf(line, sizeof line, "%d row%s", v->table->nrow, v->table->nrow == 1 ? "" : "s");
        ui_flow(igCalcTextSize(line, NULL, false, -1).x, -1);
        igAlignTextToFramePadding();
        ui_text(UI_DIM, line);
    }
    return changed;
}

/* One editable cell. True when the user finished changing it; the new text is in done_text. */
static bool cell(const PeTable *t, int row, int col, bool bad) {
    char text[EDIT_CAP];
    const char *full = pe_table_text(t, row, col);
    if (strlen(full) >= EDIT_CAP) {
        igTextUnformatted(full, NULL);
        return false;
    }
    const bool editing = row == edit_row && col == edit_col;
    strcpy(text, full);
    igPushID_Int(col);
    igSetNextItemWidth(-1);
    char *buf = editing ? edit_text : text;
    igInputText("##cell", buf, EDIT_CAP, ImGuiInputTextFlags_AutoSelectAll, NULL, NULL);
    /* When the user clicks from one cell to another, either may be drawn first. */
    const bool done = igIsItemDeactivatedAfterEdit();
    if (done) strcpy(done_text, buf);
    if (igIsItemDeactivated() && editing) edit_row = edit_col = -1;
    if (igIsItemActivated()) {
        edit_row = row;
        edit_col = col;
        strcpy(edit_text, text);
    }
    if (bad || (row == mark_row && col == mark_col)) {
        const ImVec2_c a = igGetItemRectMin(), b = igGetItemRectMax();
        ImDrawList_AddRect(igGetWindowDrawList(), a, b, ui_color32(bad ? UI_ERROR : UI_ACCENT), 0, row == mark_row && col == mark_col ? 3 : 1.5f, 0);
    }
    if (row == show_row && col == show_col) {
        igSetScrollHereX(0.5f);
        igSetScrollHereY(0.5f);
        show_row = show_col = -1;
    }
    igPopID();
    return done;
}

static bool grid(PeSession *s, const PeView *v) {
    const PeTable *t = v->table;
    bool finished = false;
    int row = 0, col = 0, doomed = -1;
    if (!igBeginTable("grid", t->ncol + 1, ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable,
                      (ImVec2_c){0, 0}, 0))
        return false;
    ColumnUse use[PE_MAX_COLUMNS + 1];
    igTableSetupColumn("", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, igGetFontSize() * 3, 0);
    for (int c = 0; c < t->ncol; c++) {
        use[c] = column_use(v, c);
        igTableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, igGetFontSize() * (ui_compact() ? 5.5f : 7), 0);
    }
    igTableSetupScrollFreeze(1, 1);
    igTableNextRow(ImGuiTableRowFlags_Headers, 0);
    for (int c = 0; c < t->ncol; c++) {
        if (!igTableSetColumnIndex(c + 1)) continue;
        igTextUnformatted(t->names[c], NULL);
        igPushStyleColor_Vec4(ImGuiCol_Text, ui_color(use[c] == COL_UNUSED ? UI_DIM : UI_ACCENT));
        igTextUnformatted(USE_TEXT[use[c]], NULL);
        igPopStyleColor(1);
    }
    igPushStyleColor_Vec4(ImGuiCol_FrameBg, (ImVec4_c){0, 0, 0, 0});
    igPushStyleVar_Float(ImGuiStyleVar_FrameBorderSize, 0);
    igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, ui_cell_padding());
    ImGuiListClipper *clip = ImGuiListClipper_ImGuiListClipper();
    ImGuiListClipper_Begin(clip, t->nrow, -1);
    if (show_row >= 0 && show_row < t->nrow) ImGuiListClipper_IncludeItemByIndex(clip, show_row);
    if (edit_row >= 0 && edit_row < t->nrow) ImGuiListClipper_IncludeItemByIndex(clip, edit_row); /* keeps an edit alive while scrolling */
    while (ImGuiListClipper_Step(clip)) {
        for (int r = clip->DisplayStart; r < clip->DisplayEnd; r++) {
            igTableNextRow(0, 0);
            igTableSetColumnIndex(0);
            igPushID_Int(r);
            char number[16];
            snprintf(number, sizeof number, "%d", r + 1);
            igAlignTextToFramePadding();
            if (ui_link(UI_DIM, number)) igOpenPopup_Str("row", 0);
            igSetItemTooltip("%s", "Click to delete this row");
            if (igBeginPopup("row", 0)) {
                char label[40];
                snprintf(label, sizeof label, "Delete row %d", r + 1);
                if (igMenuItem_Bool(label, NULL, false, true)) doomed = r;
                igEndPopup();
            }
            for (int c = 0; c < t->ncol; c++) {
                const bool wanted = (r == show_row && c == show_col) || (r == edit_row && c == edit_col);
                if (!igTableSetColumnIndex(c + 1) && !wanted) continue;
                if (!cell(t, r, c, cell_is_bad(use[c], pe_table_cell(t, r, c)->kind))) continue;
                finished = true;
                row = r;
                col = c;
            }
            igPopID();
        }
    }
    ImGuiListClipper_destroy(clip);
    igPopStyleVar(2);
    igPopStyleColor(1);
    igEndTable();
    if (doomed >= 0) {
        mark_row = mark_col = edit_row = edit_col = -1;
        return pe_session_delete_row(s, doomed);
    }
    if (!finished) return false;
    if (row == mark_row && col == mark_col) mark_row = mark_col = -1;
    return pe_session_edit_cell(s, row, col, done_text); /* last: it replaces what v points to */
}

bool pe_data_pane_draw(PeSession *s) {
    PeView v;
    pe_session_view(s, &v);
    if (!v.table->ncol) return empty_state(s);
    const bool changed = toolbar(s, &v);
    pe_session_view(s, &v);
    return (v.table->ncol && grid(s, &v)) || changed;
}
