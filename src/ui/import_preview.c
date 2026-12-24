/* What a file will become, before it becomes that. */
#include "import.h"
#include "q_util.h"
#include "ui/data_pane.h"
#include "ui/help.h"
#include "ui/theme.h"

#include <stdio.h>
#include <string.h>

enum { PREVIEW_ROWS = 20, SHOWN_RUNS = 8 };

static PeImport im;
static bool offered, is_open, stale;
static int shown_file;
static int bad_cells;
static char runs[400];

void pe_import_file(const char *name, const void *bytes, size_t len) { pe_import_add(&im, name, bytes, len); }

void pe_import_offer(void) {
    if (!im.n) return;
    offered = stale = true;
}

bool pe_import_open(void) { return is_open || offered; }

/* Would this cell stop the model from using the column? */
static bool cell_is_bad(const PeModel *m, const char *column, PeCellKind kind) {
    if (!m || kind == PE_CELL_NUM) return false;
    for (int i = 0; i < m->nsym; i++) {
        const PeSymbol *y = &m->sym[i];
        if (strcmp(y->name, column) != 0 || y->role == PE_FIXED) continue;
        return kind != PE_CELL_BLANK || y->role != PE_EQUATION;
    }
    return false;
}

static int run_column(const PeRawTable *r) {
    for (int c = 0; c < r->ncol; c++)
        if (!strcmp(r->names[c], "run")) return c;
    return -1;
}

static void describe_runs(void) {
    int n = 0, len = 0;
    const char *seen[SHOWN_RUNS]; /* whole labels: they may differ only at the end */
    runs[0] = 0;
    bool any = false, more = false;
    for (int i = 0; i < im.n; i++) any = any || (im.files[i].ok && run_column(&im.files[i].raw) >= 0);
    if (!any && im.n < 2) return;
    if (!any) {
        snprintf(runs, sizeof runs, "Each file becomes one run, named after the file.");
        return;
    }
    for (int i = 0; i < im.n; i++) {
        const PeRawTable *r = &im.files[i].raw;
        const int c = im.files[i].ok ? run_column(r) : -1;
        for (int k = 0; c >= 0 && k < r->nrow && !more; k++) {
            const char *name = r->pool + r->cells[k * r->ncol + c].text;
            int j = 0;
            while (j < n && strcmp(seen[j], name) != 0) j++;
            if (j < n || !name[0]) continue;
            if (n == SHOWN_RUNS) more = true;
            else seen[n++] = name;
        }
    }
    len = snprintf(runs, sizeof runs, "Runs: ");
    for (int j = 0; j < n && len < (int)sizeof runs - 80; j++)
        len += snprintf(runs + len, sizeof runs - (size_t)len, "%s%.30s", j ? ", " : "", seen[j]);
    snprintf(runs + len, sizeof runs - (size_t)len, "%s%s", more ? ", ..." : ".",
             im.n > 1 ? " Rows with the same run name count as one run, also across files." : "");
}

static void refresh(const PeView *v) {
    pe_import_check(&im, v->table);
    if (shown_file >= im.n) shown_file = 0;
    bad_cells = 0;
    for (int i = 0; i < im.n; i++) {
        const PeRawTable *r = &im.files[i].raw;
        for (int c = 0; im.files[i].ok && c < r->ncol; c++)
            for (int k = 0; k < r->nrow; k++) bad_cells += cell_is_bad(v->model, r->names[c], r->cells[k * r->ncol + c].kind);
    }
    describe_runs();
    stale = false;
}

static f32 width_of(const char *text) { return igCalcTextSize(text, NULL, false, -1).x; }

static void options(const PeView *v) {
    static const char *const names[] = {"Detect", "Comma", "Semicolon", "Tab"};
    static const char delims[] = {0, ',', ';', '\t'};
    int at = 0;
    while (delims[at] != im.options.delim) at++;
    igAlignTextToFramePadding();
    igTextUnformatted("Separator", NULL);
    ui_same_line();
    igSetNextItemWidth(igGetFontSize() * 8);
    if (igCombo_Str_arr("##separator", &at, names, 4, -1)) {
        im.options.delim = delims[at];
        stale = true;
    }
    const f32 box = igGetFrameHeight() + igGetStyle()->ItemInnerSpacing.x;
    ui_flow(box + width_of("Decimal comma"), 20);
    if (igCheckbox("Decimal comma", &im.options.decimal_comma)) stale = true;
    igSetItemTooltip("%s", "Read 1,5 as one and a half.");
    ui_flow(box + width_of("First row is data"), 20);
    if (igCheckbox("First row is data", &im.options.first_row_is_data)) stale = true;
    igSetItemTooltip("%s", "The file has no column names. Type them above each column.");
    if (!v->table->ncol) {
        im.append = false;
        return;
    }
    if (igRadioButton_Bool("Replace the current data", !im.append) && im.append) im.append = false, stale = true;
    ui_flow(box + width_of("Add to the current data"), 20);
    if (igRadioButton_Bool("Add to the current data", im.append) && !im.append) im.append = stale = true;
}

static void file_list(void) {
    for (int i = 0; i < im.n; i++) {
        const PeImportFile *f = &im.files[i];
        char line[260];
        const char d = f->raw.delim;
        if (f->ok)
            snprintf(line, sizeof line, "%s: %d row%s, %d column%s, separated by %s", f->name, f->raw.nrow, f->raw.nrow == 1 ? "" : "s",
                     f->raw.ncol, f->raw.ncol == 1 ? "" : "s", d == '\t' ? "tabs" : d == ';' ? "semicolons" : "commas");
        else snprintf(line, sizeof line, "%s: not usable yet", f->name);
        igPushID_Int(i);
        if (im.n == 1) {
            ui_text(f->ok ? UI_TEXT : UI_ERROR, line);
        } else {
            igPushStyleColor_Vec4(ImGuiCol_Text, ui_color(f->ok ? UI_TEXT : UI_ERROR));
            if (igSelectable_Bool("##file", shown_file == i, 0, (ImVec2_c){0, 0})) shown_file = i;
            igSameLine(igGetStyle()->WindowPadding.x, 0);
            igTextUnformatted(line, NULL);
            igPopStyleColor(1);
        }
        igPopID();
    }
}

static void sample(const PeView *v, f32 height) {
    const PeRawTable *r = &im.files[shown_file].raw;
    const bool typed = im.options.first_row_is_data && im.nnames == r->ncol;
    if (!igBeginTable("sample", r->ncol, ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg,
                      (ImVec2_c){0, height}, 0))
        return;
    for (int c = 0; c < r->ncol; c++) igTableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, igGetFontSize() * 7, 0);
    igTableSetupScrollFreeze(0, 1);
    igTableNextRow(ImGuiTableRowFlags_Headers, 0);
    for (int c = 0; c < r->ncol; c++) {
        if (!igTableSetColumnIndex(c)) continue;
        igPushID_Int(c);
        if (typed) {
            igSetNextItemWidth(-1);
            if (igInputText("##name", im.names[c], PE_NAME_CAP, 0, NULL, NULL)) stale = true;
        } else {
            igTextUnformatted(r->names[c], NULL);
            if (strcmp(r->names[c], r->original_names[c]) != 0) {
                char was[150];
                snprintf(was, sizeof was, "was \"%s\"", r->original_names[c]);
                igPushStyleColor_Vec4(ImGuiCol_Text, ui_color(UI_WARN));
                igTextUnformatted(was, NULL);
                igPopStyleColor(1);
            }
        }
        igPopID();
    }
    for (int k = 0; k < r->nrow && k < PREVIEW_ROWS; k++) {
        igTableNextRow(0, 0);
        for (int c = 0; c < r->ncol; c++) {
            if (!igTableSetColumnIndex(c)) continue;
            const PeCell *cell = &r->cells[k * r->ncol + c];
            const bool bad = cell_is_bad(v->model, r->names[c], cell->kind);
            if (bad) {
                ImVec4_c tint = ui_color(UI_ERROR);
                tint.w = 0.2f;
                igTableSetBgColor(ImGuiTableBgTarget_CellBg, igGetColorU32_Vec4(tint), -1);
            }
            igTextUnformatted(r->pool + cell->text, NULL);
        }
    }
    igEndTable();
}

bool pe_import_draw(PeSession *s) {
    if (offered) igOpenPopup_Str("Import data", 0);
    offered = false;
    const ImGuiViewport *vp = igGetMainViewport();
    ImVec2_c size = {vp->WorkSize.x * 0.75f, vp->WorkSize.y * 0.85f};
    size.x = MIN(size.x, 900);
    size.y = MIN(size.y, 680);
    const ImGuiCond when = ui_compact() ? ImGuiCond_Always : ImGuiCond_Appearing; /* a phone can be turned */
    if (ui_compact()) size = (ImVec2_c){vp->WorkSize.x - 12, vp->WorkSize.y - 12};
    igSetNextWindowSize(size, when);
    igSetNextWindowPos((ImVec2_c){vp->WorkPos.x + vp->WorkSize.x / 2, vp->WorkPos.y + vp->WorkSize.y / 2}, when,
                       (ImVec2_c){0.5f, 0.5f});
    is_open = igBeginPopupModal("Import data", NULL, ImGuiWindowFlags_NoSavedSettings | (ui_compact() ? ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove : 0));
    if (!is_open) return false;
    PeView v;
    pe_session_view(s, &v);
    if (stale) refresh(&v);

    bool done = false, imported = false;
    const f32 footer = igGetFrameHeightWithSpacing() + 8;
    if (igBeginChild_Str("body", (ImVec2_c){0, -footer}, 0, 0)) {
        file_list();
        options(&v);
        igSeparator();
        pe_help_messages(&im.problems, UI_ERROR, NULL);
        pe_help_messages(&im.notes, UI_WARN, NULL);
        if (runs[0]) ui_text(UI_DIM, runs);
        if (bad_cells) {
            char line[160];
            snprintf(line, sizeof line, "%d cell%s in columns your model uses cannot be used as a number. You can import and correct them in the table.",
                     bad_cells, bad_cells == 1 ? "" : "s");
            ui_text(UI_WARN, line);
        }
        const PeImportFile *f = &im.files[shown_file];
        if (f->ok) {
            char line[80];
            snprintf(line, sizeof line, f->raw.nrow > PREVIEW_ROWS ? "First %d of %d rows" : "All rows", PREVIEW_ROWS, f->raw.nrow);
            ui_text(UI_DIM, line);
            const f32 room = igGetContentRegionAvail().y;
            sample(&v, MAX(room, 160));
        }
    }
    igEndChild();
    igBeginDisabled(im.problems.total > 0 || stale);
    if (ui_primary_button("Import")) done = imported = pe_import_commit(&im, s);
    igEndDisabled();
    ui_same_line();
    if (igButton("Cancel", (ImVec2_c){0, 0}) || ui_escape()) done = true;
    ui_same_line();
    if (igButton("Data format", (ImVec2_c){0, 0})) pe_help_open("data-format");
    if (done) {
        pe_import_clear(&im);
        igCloseCurrentPopup();
        is_open = false;
    }
    pe_help_draw(); /* inside, so that it can be used while the preview is open */
    igEndPopup();
    return imported;
}
