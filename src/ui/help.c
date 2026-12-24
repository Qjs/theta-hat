#include "ui/help.h"
#include "core/helptext.h"
#include "q_util.h"

#include <stdio.h>
#include <string.h>

static const struct {
    const char *title;
    const u8 *text;
} PAGES[] = {{"Data format", pe_help_data_format}, {"Model language", pe_help_model_language}};
enum { NPAGES = ARRAY_LEN(PAGES) };

static bool open_now, raise;
static int select_page = -1;
static char target[80]; /* scroll to this heading when it is drawn */
static int drawn_frame = -1;

void pe_help_open(const char *topic) {
    open_now = raise = true;
    snprintf(target, sizeof target, "%s", topic);
    for (int p = 0; p < NPAGES; p++) {
        PeHelpBlock b;
        for (const char *at = (const char *)PAGES[p].text; pe_help_next(&at, &b);) {
            char a[80];
            if (b.kind != PE_HELP_HEADING) continue;
            pe_help_anchor(b.text, b.len, a, sizeof a);
            if (strcmp(a, topic) != 0) continue;
            select_page = p;
            return;
        }
    }
}

static void wrapped(const char *text, int len) {
    igPushTextWrapPos(0);
    igTextUnformatted(text, text + len);
    igPopTextWrapPos();
}

static void code(const PeHelpBlock *b, int index) {
    const bool good = b->tag_len >= 5 && !strncmp(b->tag + b->tag_len - 5, "valid", 5) &&
                      !(b->tag_len >= 7 && !strncmp(b->tag + b->tag_len - 7, "invalid", 7));
    int lines = 0;
    for (int i = 0; i < b->len; i++) lines += b->text[i] == '\n';
    ui_text(good ? UI_OK : UI_ERROR, good ? "Works" : "Refused");
    igPushFont(ui_font_mono, 0);
    igPushStyleColor_Vec4(ImGuiCol_ChildBg, ui_color(UI_FIELD));
    igPushID_Int(index);
    const ImGuiStyle *st = igGetStyle();
    const f32 h = (f32)lines * igGetFontSize() + 2 * st->WindowPadding.y;
    igPushStyleVar_Vec2(ImGuiStyleVar_ItemSpacing, (ImVec2_c){0, 0});
    if (igBeginChild_Str("code", (ImVec2_c){0, h}, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollWithMouse))
        igTextUnformatted(b->text, b->text + b->len);
    igEndChild();
    igPopStyleVar(1);
    igPopID();
    igPopStyleColor(1);
    igPopFont();
}

static void page(const char *text) {
    PeHelpBlock b;
    int index = 0;
    while (pe_help_next(&text, &b)) {
        switch (b.kind) {
        case PE_HELP_HEADING: {
            if (b.level > 1) igSpacing();
            igPushFont(ui_font_title, b.level == 1 ? 22.0f : 17.0f);
            wrapped(b.text, b.len);
            igPopFont();
            char a[80];
            pe_help_anchor(b.text, b.len, a, sizeof a);
            if (target[0] && !strcmp(a, target)) {
                igSetScrollHereY(0);
                target[0] = 0;
            }
            break;
        }
        case PE_HELP_PARAGRAPH: wrapped(b.text, b.len); break;
        case PE_HELP_BULLET:
            igBullet();
            ui_same_line();
            wrapped(b.text, b.len);
            break;
        case PE_HELP_CODE: code(&b, index); break;
        }
        index++;
    }
}

void pe_help_draw(void) {
    if (!open_now || drawn_frame == igGetFrameCount()) return;
    drawn_frame = igGetFrameCount();
    const ImGuiViewport *vp = igGetMainViewport();
    const f32 w = vp->WorkSize.x < 700 ? vp->WorkSize.x : 620, h = vp->WorkSize.y * 0.8f;
    if (ui_compact()) {
        igSetNextWindowPos(vp->WorkPos, ImGuiCond_Always, (ImVec2_c){0, 0});
        igSetNextWindowSize(vp->WorkSize, ImGuiCond_Always);
    } else {
        igSetNextWindowPos((ImVec2_c){vp->WorkPos.x + vp->WorkSize.x - w - 24, vp->WorkPos.y + 24}, ImGuiCond_FirstUseEver, (ImVec2_c){0, 0});
        igSetNextWindowSize((ImVec2_c){w, h}, ImGuiCond_FirstUseEver);
    }
    if (raise) igSetNextWindowFocus();
    raise = false;
    igPushStyleVar_Float(ImGuiStyleVar_WindowBorderSize, 1);
    if (igBegin("Help", &open_now, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | (ui_compact() ? ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove : 0)) && igBeginTabBar("pages", 0)) {
        for (int p = 0; p < NPAGES; p++) {
            if (!igBeginTabItem(PAGES[p].title, NULL, select_page == p ? ImGuiTabItemFlags_SetSelected : 0)) continue;
            if (igBeginChild_Str("text", (ImVec2_c){0, 0}, 0, 0)) page((const char *)PAGES[p].text);
            igEndChild();
            igEndTabItem();
            if (select_page == p) select_page = -1;
        }
        igEndTabBar();
    }
    igEnd();
    igPopStyleVar(1);
}

int pe_help_messages(const PeDiags *d, UiColor c, const char *prefix) {
    char line[300];
    int clicked = -1;
    const f32 link = igCalcTextSize("Help", NULL, false, -1).x;
    for (int i = 0; i < d->n; i++) {
        const PeDiag *m = &d->items[i];
        const bool located = prefix && m->line > 0;
        if (located && prefix[0]) snprintf(line, sizeof line, "%s %d: %s", prefix, m->line, m->msg);
        else snprintf(line, sizeof line, "%s", m->msg);
        igPushID_Int(i);
        const f32 right = igGetCursorPosX() + igGetContentRegionAvail().x;
        igPushTextWrapPos(m->help ? right - link - 16 : 0);
        igPushStyleColor_Vec4(ImGuiCol_Text, ui_color(c));
        igTextUnformatted(line, NULL);
        igPopStyleColor(1);
        igPopTextWrapPos();
        if (located && ui_link_behavior(c)) clicked = i;
        if (m->help) {
            igSameLine(right - link, 0);
            if (ui_link(UI_ACCENT, "Help")) pe_help_open(m->help);
        }
        igPopID();
    }
    if (d->total > d->n) {
        snprintf(line, sizeof line, "... and %d more.", d->total - d->n);
        ui_text(c, line);
    }
    return clicked;
}
