#include "ui/app.h"
#include "platform/files.h"
#include "q_util.h"
#include "session.h"
#include "ui/data_pane.h"
#include "ui/editor.h"
#include "ui/help.h"
#include "ui/math.h"
#include "ui/params_pane.h"
#include "ui/plots.h"
#include "ui/status_pane.h"
#include "ui/theme.h"

#include <math.h>
#include <string.h>

static PeSession *session;
/* Shares given to the left column, the editor, the plots, and the data table within the rest. */
static f32 split_x = 0.40f, split_left = 0.58f, split_right = 0.5f, split_data = 0.5f;
static bool own_work;        /* the user changed something since an example was loaded */
static int wanted_example = -1; /* waiting for the user to agree */

bool pe_app_init(void) {
    session = pe_session_new();
    return session != NULL;
}

void pe_app_shutdown(void) {
    pe_session_free(session);
    session = NULL;
}

bool pe_app_busy(void) {
    PeView v;
    pe_session_view(session, &v);
    return (v.started && v.fit_status == PE_FIT_RUNNING) || v.boot_running || pe_plots_busy();
}

void pe_app_event(const SDL_Event *e) { pe_files_event(e); }

void pe_app_file(const char *name, const void *bytes, size_t len) { pe_import_file(name, bytes, len); }
void pe_app_files_done(void) { pe_import_offer(); }
void pe_app_pasted_text(const char *utf8) {
    if (pe_import_open() || !utf8[0]) return;
    pe_import_file("pasted data", utf8, strlen(utf8));
    pe_import_offer();
}

static void load_example(int i) {
    pe_session_load_example(session, i);
    pe_editor_reload(session);
    own_work = false;
}

void pe_app_example_items(void) {
    for (int i = 0; i < pe_example_count(); i++)
        if (igMenuItem_Bool(pe_example_title(i), NULL, false, true)) wanted_example = i;
}

static void confirm_example(void) {
    if (wanted_example < 0) return;
    if (!own_work) {
        load_example(wanted_example);
        wanted_example = -1;
        return;
    }
    const char *title = "Load example";
    if (!igIsPopupOpen_Str(title, 0)) igOpenPopup_Str(title, 0);
    if (!igBeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    igTextUnformatted("This replaces your model, data and start values.", NULL);
    if (ui_primary_button("Replace")) {
        load_example(wanted_example);
        wanted_example = -1;
        igCloseCurrentPopup();
    }
    ui_same_line();
    if (igButton("Keep my work", (ImVec2_c){0, 0}) || ui_escape()) {
        wanted_example = -1;
        igCloseCurrentPopup();
    }
    igEndPopup();
}

static bool about; /* open the dialog at the next frame */

static void about_dialog(void) {
    const char *title = "About Theta-hat";
    if (about) igOpenPopup_Str(title, 0);
    about = false;
    igSetNextWindowPos(ImGuiViewport_GetCenter(igGetMainViewport()), ImGuiCond_Always, (ImVec2_c){0.5f, 0.5f});
    if (!igBeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    const f32 em = igGetFontSize();
    ui_logo(roundf(5 * em), 0);
    igSameLine(0, em);
    igBeginGroup();
    igPushFont(ui_font_title, 22);
    ui_text(UI_TEXT, "Theta-hat");
    igPopFont();
    ui_text(UI_DIM, "Version " PE_VERSION " \xC2\xB7 QED Laboratory");
    ui_text(UI_TEXT, "Fit your own equations to your own data.");
    igEndGroup();
    igSpacing();
    igPushTextWrapPos(igGetCursorPosX() + 28 * em);
    igTextUnformatted("A theta with a hat is how statistics writes an estimated parameter. "
                      "Everything runs on your computer, and your data stay there.", NULL);
    igPopTextWrapPos();
    igSpacing();
    if (ui_primary_button("Close") || ui_escape()) igCloseCurrentPopup();
    igEndPopup();
}

static void menu(void) {
    if (!igBeginMainMenuBar()) return;
    ui_logo(igGetFrameHeight() - 6, igGetFrameHeight());
    if (igBeginMenu("Data", true)) {
        if (igMenuItem_Bool("Open data...", NULL, false, true)) pe_files_open();
        igEndMenu();
    }
    if (igBeginMenu("Examples", true)) {
        pe_app_example_items();
        igEndMenu();
    }
    if (igBeginMenu("View", true)) {
        if (igMenuItem_Bool("Light", NULL, !ui_theme_is_dark(), true)) ui_theme_set(false);
        if (igMenuItem_Bool("Dark", NULL, ui_theme_is_dark(), true)) ui_theme_set(true);
        igEndMenu();
    }
    if (igBeginMenu("Help", true)) {
        if (igMenuItem_Bool("Data format", NULL, false, true)) pe_help_open("data-format");
        if (igMenuItem_Bool("Model language", NULL, false, true)) pe_help_open("model-language");
        igSeparator();
        if (igMenuItem_Bool("About Theta-hat", NULL, false, true)) about = true;
        igEndMenu();
    }
    igEndMainMenuBar();
}

/* A draggable gap between two panes. share is the first pane's part of total. */
static void splitter(const char *name, ImVec2_c at, ImVec2_c size, bool upright, f32 *share, f32 total, f32 least) {
    const ImRect_c box = {at, {at.x + size.x, at.y + size.y}};
    f32 a = *share * total, b = total - a;
    const ImGuiID id = igGetID_Str(name);
    igItemAdd(box, id, NULL, ImGuiItemFlags_NoNav);
    if (igSplitterBehavior(box, id, upright ? ImGuiAxis_X : ImGuiAxis_Y, &a, &b, least, least, 3, 0, 0)) *share = a / total;
}

static f32 clamp_share(f32 share, f32 total, f32 least) {
    const f32 low = least / total;
    return share < low ? low : share > 1 - low ? 1 - low : share;
}

void pe_app_frame(void) {
    pe_session_tick(session, 8);
    menu();
    about_dialog();
    if (igIsKeyChordPressed_InputFlags(ImGuiMod_Ctrl | ImGuiKey_Enter, ImGuiInputFlags_None, 0)) pe_status_fit(session);

    const ImGuiViewport *vp = igGetMainViewport();
    igSetNextWindowPos(vp->WorkPos, ImGuiCond_Always, (ImVec2_c){0, 0});
    igSetNextWindowSize(vp->WorkSize, ImGuiCond_Always);
    igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2_c){6, 6});
    igBegin("main", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                              ImGuiWindowFlags_NoBringToFrontOnFocus);
    igPopStyleVar(1);
    const f32 gap = 6, least = 140;
    const ImVec2_c at = igGetCursorScreenPos(), room = igGetContentRegionAvail();
    split_x = clamp_share(split_x, room.x, 320);
    split_left = clamp_share(split_left, room.y, least);
    const f32 left = split_x * room.x - gap / 2, right = room.x - left - gap, top = split_left * room.y - gap / 2;

    if (ui_pane_begin("Model", left, top) && pe_editor_draw(session)) own_work = true;
    ui_pane_end();
    igSetCursorScreenPos((ImVec2_c){at.x, at.y + top + gap});
    if (ui_pane_begin("Status", left, room.y - top - gap)) pe_status_pane_draw(session);
    ui_pane_end();
    const f32 x = at.x + left + gap, rest = room.y - split_right * room.y;
    split_right = clamp_share(split_right, room.y, least);
    split_data = clamp_share(split_data, rest, least * 0.7f);
    const f32 plots = split_right * room.y - gap / 2, below = at.y + plots + gap, data = split_data * rest - gap / 2;
    igSetCursorScreenPos((ImVec2_c){x, at.y});
    if (ui_pane_begin("Plots", right, plots)) pe_plots_draw(session);
    ui_pane_end();
    igSetCursorScreenPos((ImVec2_c){x, below});
    if (ui_pane_begin("Data", right, data) && pe_data_pane_draw(session)) own_work = true;
    ui_pane_end();
    igSetCursorScreenPos((ImVec2_c){x, below + data + gap});
    if (ui_pane_begin("Parameters", right, at.y + room.y - below - data - gap) && pe_params_pane_draw(session)) own_work = true;
    ui_pane_end();

    igPushStyleColor_Vec4(ImGuiCol_Separator, (ImVec4_c){0, 0, 0, 0});
    splitter("split_x", (ImVec2_c){at.x + left, at.y}, (ImVec2_c){gap, room.y}, true, &split_x, room.x, 320);
    splitter("split_left", (ImVec2_c){at.x, at.y + top}, (ImVec2_c){left, gap}, false, &split_left, room.y, least);
    splitter("split_right", (ImVec2_c){x, at.y + plots}, (ImVec2_c){right, gap}, false, &split_right, room.y, least);
    splitter("split_data", (ImVec2_c){x, below + data}, (ImVec2_c){right, gap}, false, &split_data, rest, least * 0.7f);
    igPopStyleColor(1);
    igEnd();
    confirm_example();
    if (pe_import_draw(session)) own_work = true;
    pe_help_draw();
}
