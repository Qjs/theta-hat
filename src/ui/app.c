#include "ui/app.h"
#include "platform/files.h"
#include "platform/helpers.h"
#include "project.h"
#include "q_util.h"
#include "session.h"
#include "ui/data_pane.h"
#include "ui/editor.h"
#include "ui/fingers.h"
#include "ui/help.h"
#include "ui/math.h"
#include "ui/params_pane.h"
#include "ui/plots.h"
#include "ui/status_pane.h"
#include "ui/theme.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void read_project(const char *name, const void *bytes, size_t len);

static PeSession *session;
/* Shares given to the left column, the editor, the plots, and the data table within the rest. */
static f32 split_x = 0.40f, split_left = 0.58f, split_right = 0.5f, split_data = 0.5f;
static bool own_work;        /* the user changed something since an example was loaded */
static int wanted_example = -1; /* waiting for the user to agree */
static PeProject project;    /* read, and waiting for the user to agree */
static bool project_waiting;
static char project_file[128] = "project.theta";
static char waiting_file[128];
static PeDiags problems; /* why a project was not opened or saved */
static const char *problems_title;
static int save_in; /* frames until saving, so that a field being edited hands over its text first */

bool pe_app_init(void) {
    session = pe_session_new();
    return session != NULL;
}

void pe_app_shutdown(void) {
    pe_project_free(&project);
    pe_session_free(session);
    session = NULL;
}

bool pe_app_busy(void) {
    PeView v;
    pe_session_view(session, &v);
    return (v.started && v.fit_status == PE_FIT_RUNNING) || v.boot_running || pe_plots_busy() || save_in;
}

void pe_app_event(const SDL_Event *e) { pe_files_event(e); }

void pe_app_file(const char *name, const void *bytes, size_t len) {
    if (pe_project_name(name)) read_project(name, bytes, len);
    else pe_import_file(name, bytes, len);
}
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
    strcpy(project_file, "project.theta");
}

void pe_app_example_items(void) {
    for (int i = 0; i < pe_example_count(); i++) {
        char title[120];
        snprintf(title, sizeof title, "%s", pe_example_title(i));
        if (ui_compact()) title[strcspn(title, "(")] = 0; /* a remark at the end would not fit; the model has it too */
        igPushID_Int(i);
        if (igMenuItem_Bool(title, NULL, false, true)) wanted_example = i;
        igPopID();
    }
}

/* May the user's work be replaced? 1 for yes, -1 for no, 0 while the question is open. */
static int agreed(const char *title) {
    if (!own_work) return 1;
    int answer = 0;
    if (!igIsPopupOpen_Str(title, 0)) igOpenPopup_Str(title, 0);
    if (!igBeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return 0;
    igPushTextWrapPos(ui_fit_width(30));
    igTextUnformatted("This replaces your model, data and start values.", NULL);
    igPopTextWrapPos();
    if (ui_primary_button("Replace")) answer = 1;
    ui_same_line();
    if (igButton("Keep my work", (ImVec2_c){0, 0}) || ui_escape()) answer = -1;
    if (answer) igCloseCurrentPopup();
    igEndPopup();
    return answer;
}

static void confirm_example(void) {
    if (wanted_example < 0) return;
    const int answer = agreed("Load example");
    if (answer > 0) load_example(wanted_example);
    if (answer) wanted_example = -1;
}

/* ---- projects ---- */

static void read_project(const char *name, const void *bytes, size_t len) {
    pe_project_free(&project);
    pe_diag_clear(&problems);
    project_waiting = pe_project_read(&project, name, bytes, len, &problems);
    if (project_waiting) snprintf(waiting_file, sizeof waiting_file, "%s", name);
    else problems_title = "Project not opened";
}

static void confirm_project(void) {
    const int answer = agreed("Open project");
    if (!answer) return;
    project_waiting = false;
    if (answer > 0 && pe_project_open(&project, session)) {
        strcpy(project_file, waiting_file);
        pe_editor_reload(session);
        own_work = false;
    } else if (answer > 0) {
        pe_diag_clear(&problems);
        pe_diag_add(&problems, 0, 0, 0, "There is not enough memory to open this project.");
        problems_title = "Project not opened";
    }
    pe_project_free(&project);
}

static void ask_to_save(void) {
    if (!pe_editor_active()) igClearActiveID();
    save_in = 2;
}

static void save_project(void) {
    if (!save_in || --save_in) return;
    pe_editor_flush(session);
    pe_diag_clear(&problems);
    char *text = pe_project_write(session, &problems);
    if (text) pe_files_save(project_file, text);
    else problems_title = "Project not saved";
    free(text);
}

static void show_problems(void) {
    if (!problems_title) return;
    if (!igIsPopupOpen_Str(problems_title, 0)) igOpenPopup_Str(problems_title, 0);
    igSetNextWindowSize((ImVec2_c){ui_fit_width(34), 0}, ImGuiCond_Always);
    if (!igBeginPopupModal(problems_title, NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    pe_help_messages(&problems, UI_ERROR, NULL);
    if (problems.total > problems.n) ui_text(UI_DIM, "There are more problems of this kind.");
    ui_text(UI_DIM, "Your work here has not changed.");
    /* Another project may have been read, or this one saved, while this was open. */
    if (ui_primary_button("Close") || ui_escape() || !problems.total) {
        problems_title = NULL;
        igCloseCurrentPopup();
    }
    pe_help_draw(); /* inside, so that it can be used while this is open */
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
    if (!ui_compact()) ui_text(UI_TEXT, "Fit your own equations to your own data.");
    igEndGroup();
    igSpacing();
    igPushTextWrapPos(ui_fit_width(28));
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
    if (igBeginMenu("File", true)) {
        if (igMenuItem_Bool("Open project or data...", NULL, false, true)) pe_files_open();
        if (igMenuItem_Bool("Save project", "Ctrl+S", false, true)) ask_to_save();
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

/* Refits go to the helpers where there are some, and otherwise fill the time between frames. */
int pe_app_boot_claim(int id, int most, int *from) { return pe_session_boot_claim(session, id, most, from); }
bool pe_app_boot_put(int id, int from, int n, const f64 *results, size_t len) {
    return pe_session_boot_put(session, id, from, n, results, len);
}
void pe_app_boot_alone(void) { pe_session_boot_alone(session); }

static void share_bootstrap(void) {
    static int seen, helped; /* the last bootstrap met, and the one the helpers have */
    PeView v;
    pe_session_view(session, &v);
    if (helped && !(v.boot_running && v.boot_id == helped)) {
        pe_helpers_stop();
        helped = 0;
    }
    if (!v.boot_running || v.boot_id == seen) return;
    seen = v.boot_id;
    size_t len;
    u8 *job = pe_session_boot_share(session, &len);
    if (job && pe_helpers_start(job, len, seen)) helped = seen;
    else pe_session_boot_alone(session);
    free(job);
}

/* ---- small screens: one pane at a time ---- */

static PePane front;
void pe_app_show(PePane pane) { front = pane; }

/* Is there too little room for all panes side by side? */
static bool too_small(void) {
    const ImVec2_c size = igGetMainViewport()->Size;
    const f32 k = igGetStyle()->FontScaleDpi;
    return size.x < 840 * k || size.y < 480 * k;
}

static void pane_tabs(ImVec2_c size) {
    static const char *const names[PE_PANES] = {"Model", "Data", "Parameters", "Plots"};
    f32 text = 0;
    for (int i = 0; i < PE_PANES; i++) text += igCalcTextSize(names[i], NULL, false, -1).x;
    const f32 gap = 4, pad = (size.x - text - gap * (f32)(PE_PANES - 1)) / (f32)PE_PANES;
    for (int i = 0; i < PE_PANES; i++) {
        const bool on = front == (PePane)i;
        if (i) igSameLine(0, gap);
        igPushStyleColor_Vec4(ImGuiCol_Button, igGetStyle()->Colors[on ? ImGuiCol_ButtonActive : ImGuiCol_Button]);
        igPushStyleColor_Vec4(ImGuiCol_Text, ui_color(on ? UI_TEXT : UI_DIM));
        if (igButton(names[i], (ImVec2_c){igCalcTextSize(names[i], NULL, false, -1).x + pad, size.y})) front = (PePane)i;
        igPopStyleColor(2);
    }
}

/* The model with its messages, the data, the parameters or the plots, and below them what is
 * always needed: the button that fits, how it went, and the way to the other panes. */
static void small_layout(void) {
    const ImVec2_c at = igGetCursorScreenPos(), room = igGetContentRegionAvail();
    const f32 gap = 6, line = igGetFrameHeight();
    const bool wide = room.x > 620, typing = igGetIO_Nil()->WantTextInput && pe_fingers_used();
    const bool tabs = !(typing && room.y < 480); /* the phone's keyboard leaves little room */
    const bool fit = tabs || room.y > 230; /* sideways, it leaves only a few lines */
    const f32 bar = wide || !tabs ? line : 2 * line + gap, high = fit ? room.y - bar - gap : room.y;
    if (front != PE_PANE_MODEL) pe_editor_hidden(session);
    switch (front) {
    case PE_PANE_DATA:
        if (ui_pane_begin("Data", room.x, high) && pe_data_pane_draw(session)) own_work = true;
        ui_pane_end();
        break;
    case PE_PANE_PARAMETERS:
        if (ui_pane_begin("Parameters", room.x, high) && pe_params_pane_draw(session)) own_work = true;
        ui_pane_end();
        break;
    case PE_PANE_PLOTS:
        if (ui_pane_begin("Plots", room.x, high)) pe_plots_draw(session);
        ui_pane_end();
        break;
    default: {
        /* Beside each other on a phone held sideways. */
        const f32 w = wide && tabs ? (room.x - gap) * 0.55f : room.x, h = wide || !tabs ? high : (high - gap) * 0.5f;
        if (ui_pane_begin("Model", w, h) && pe_editor_draw(session)) own_work = true;
        ui_pane_end();
        if (!tabs) break;
        igSetCursorScreenPos(wide ? (ImVec2_c){at.x + w + gap, at.y} : (ImVec2_c){at.x, at.y + h + gap});
        if (ui_pane_begin("Status", wide ? room.x - w - gap : w, wide ? h : high - h - gap)) pe_status_pane_draw(session);
        ui_pane_end();
    }
    }
    if (!fit) return;
    igSetCursorScreenPos((ImVec2_c){at.x, at.y + high + gap});
    const f32 half = wide && tabs ? room.x * 0.45f : room.x;
    if (igBeginChild_Str("fit", (ImVec2_c){half, line}, 0, ImGuiWindowFlags_NoScrollbar)) pe_status_fit_line(session);
    igEndChild();
    if (!tabs) return;
    igSetCursorScreenPos(wide ? (ImVec2_c){at.x + half + gap, at.y + high + gap} : (ImVec2_c){at.x, at.y + high + 2 * gap + line});
    pane_tabs((ImVec2_c){wide ? room.x - half - gap : room.x, line});
}

/* All of them, with gaps that can be dragged. */
static void panes(void) {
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
}

void pe_app_frame(void) {
    ui_theme_compact(too_small());
    share_bootstrap();
    pe_session_tick(session, 8);
    if (ui_compact()) igPushStyleVarY(ImGuiStyleVar_ItemSpacing, 2 * igGetStyle()->ItemSpacing.y); /* apart enough for fingers */
    menu();
    if (ui_compact()) igPopStyleVar(1);
    about_dialog();
    if (igIsKeyChordPressed_InputFlags(ImGuiMod_Ctrl | ImGuiKey_Enter, ImGuiInputFlags_None, 0)) pe_status_fit(session);
    if (igIsKeyChordPressed_InputFlags(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_None, 0)) ask_to_save();

    const ImGuiViewport *vp = igGetMainViewport();
    igSetNextWindowPos(vp->WorkPos, ImGuiCond_Always, (ImVec2_c){0, 0});
    igSetNextWindowSize(vp->WorkSize, ImGuiCond_Always);
    igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2_c){6, 6});
    igBegin("main", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                              ImGuiWindowFlags_NoBringToFrontOnFocus);
    igPopStyleVar(1);
    if (ui_compact()) small_layout();
    else panes();
    igEnd();
    save_project();
    /* One dialog at a time; the others wait. */
    if (pe_import_open()) own_work = pe_import_draw(session) || own_work;
    else if (problems_title) show_problems();
    else if (project_waiting) confirm_project();
    else confirm_example();
    pe_help_draw();
}
