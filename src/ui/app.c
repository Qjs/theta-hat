#include "ui/app.h"
#include "platform/files.h"
#include "session.h"
#include "ui/editor.h"
#include "ui/status_pane.h"
#include "ui/theme.h"

#include <stdlib.h>

static PeSession *session;
static float split_x = 0.40f, split_left = 0.58f; /* shares given to the left column and the editor */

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
    return v.started && v.fit_status == PE_FIT_RUNNING;
}

void pe_app_event(const SDL_Event *e) { pe_files_event(e); }

void pe_app_file(const char *name, const void *bytes, size_t len) {
    (void)name;
    (void)bytes;
    (void)len;
}
void pe_app_files_done(void) {}
void pe_app_pasted_text(const char *utf8) { (void)utf8; }

static void load_example(int i) {
    pe_session_load_example(session, i);
    pe_editor_reload(session);
}

static void menu(void) {
    if (!igBeginMainMenuBar()) return;
    if (igBeginMenu("Examples", true)) {
        for (int i = 0; i < pe_example_count(); i++)
            if (igMenuItem_Bool(pe_example_title(i), NULL, false, true)) load_example(i);
        igEndMenu();
    }
    if (igBeginMenu("View", true)) {
        if (igMenuItem_Bool("Light", NULL, !ui_theme_is_dark(), true)) ui_theme_set(false);
        if (igMenuItem_Bool("Dark", NULL, ui_theme_is_dark(), true)) ui_theme_set(true);
        igEndMenu();
    }
    igEndMainMenuBar();
}

/* A draggable gap between two panes. share is the first pane's part of total. */
static void splitter(const char *name, ImVec2_c at, ImVec2_c size, bool upright, float *share, float total, float least) {
    const ImRect_c box = {at, {at.x + size.x, at.y + size.y}};
    float a = *share * total, b = total - a;
    const ImGuiID id = igGetID_Str(name);
    igItemAdd(box, id, NULL, ImGuiItemFlags_NoNav);
    if (igSplitterBehavior(box, id, upright ? ImGuiAxis_X : ImGuiAxis_Y, &a, &b, least, least, 3, 0, 0)) *share = a / total;
}

static float clamp_share(float share, float total, float least) {
    const float low = least / total;
    return share < low ? low : share > 1 - low ? 1 - low : share;
}

void pe_app_frame(void) {
    pe_session_tick(session, 8);
    menu();
    if (igIsKeyChordPressed_InputFlags(ImGuiMod_Ctrl | ImGuiKey_Enter, ImGuiInputFlags_None, 0)) pe_status_fit(session);

    const ImGuiViewport *vp = igGetMainViewport();
    igSetNextWindowPos(vp->WorkPos, ImGuiCond_Always, (ImVec2_c){0, 0});
    igSetNextWindowSize(vp->WorkSize, ImGuiCond_Always);
    igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2_c){6, 6});
    igBegin("main", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                              ImGuiWindowFlags_NoBringToFrontOnFocus);
    igPopStyleVar(1);
    const float gap = 6, least = 140;
    const ImVec2_c at = igGetCursorScreenPos(), room = igGetContentRegionAvail();
    split_x = clamp_share(split_x, room.x, 320);
    split_left = clamp_share(split_left, room.y, least);
    const float left = split_x * room.x - gap / 2, right = room.x - left - gap, top = split_left * room.y - gap / 2;

    if (ui_pane_begin("Model", left, top)) pe_editor_draw(session);
    ui_pane_end();
    igSetCursorScreenPos((ImVec2_c){at.x, at.y + top + gap});
    if (ui_pane_begin("Status", left, room.y - top - gap)) pe_status_pane_draw(session);
    ui_pane_end();
    igSetCursorScreenPos((ImVec2_c){at.x + left + gap, at.y});
    if (ui_pane_begin("Plots", right, room.y)) ui_text(UI_DIM, "Coming next.");
    ui_pane_end();

    igPushStyleColor_Vec4(ImGuiCol_Separator, (ImVec4_c){0, 0, 0, 0});
    splitter("split_x", (ImVec2_c){at.x + left, at.y}, (ImVec2_c){gap, room.y}, true, &split_x, room.x, 320);
    splitter("split_left", (ImVec2_c){at.x, at.y + top}, (ImVec2_c){left, gap}, false, &split_left, room.y, least);
    igPopStyleColor(1);
    igEnd();
}
