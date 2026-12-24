#include "ui/editor.h"
#include "core/highlight.h"
#include "q_util.h"
#include "ui/app.h"
#include "ui/fingers.h"
#include "ui/theme.h"

#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <string.h>

enum { CHECK_AFTER_MS = 250, MAX_SPANS = 4096 };

static char text[PE_MAX_SOURCE + 1];
static bool dirty, focus_next, reload_next;
static Uint64 changed_at;
static int jump_to = -1; /* byte offset */

void pe_editor_flush(PeSession *s) {
    if (!dirty) return;
    dirty = false;
    pe_session_set_text(s, text);
}

void pe_editor_reload(const PeSession *s) {
    snprintf(text, sizeof text, "%s", pe_session_text(s));
    dirty = false;
    reload_next = true;
}

static const char *line_start(int line) {
    const char *p = text;
    while (line > 1 && *p)
        if (*p++ == '\n') line--;
    return p;
}

void pe_editor_jump(int line, int col) {
    const char *p = line_start(line);
    const int len = (int)strcspn(p, "\n");
    jump_to = (int)(p - text) + (col > len ? len : col > 0 ? col - 1 : 0);
    focus_next = true;
    pe_app_show(PE_PANE_MODEL);
}

static int on_edit(ImGuiInputTextCallbackData *d) {
    if (jump_to >= 0) {
        d->CursorPos = d->SelectionStart = d->SelectionEnd = MIN(jump_to, d->BufTextLen);
        jump_to = -1;
    }
    return 0;
}

static f32 width_of(const char *a, const char *b) { return a == b ? 0 : igCalcTextSize(a, b, false, -1).x; }

/* Draw the visible lines in colour. ImGui draws the same text invisibly on top, with the caret
 * and selection. */
static void draw_text(const PeView *v, ImVec2_c origin, ImVec2_c lo, ImVec2_c hi, f32 gutter) {
    ImDrawList *dl = igGetWindowDrawList();
    const f32 h = igGetFontSize();
    int first = (int)((lo.y - origin.y) / h);
    first = MAX(first, 0);
    const char *p = line_start(first + 1);
    const char *from = p;
    f32 y = origin.y + (f32)first * h;
    int line = first + 1;
    static PeSpan spans[MAX_SPANS];
    ImDrawList_PushClipRect(dl, (ImVec2_c){lo.x - gutter, lo.y}, hi, true);
    const char *end = p;
    for (f32 yy = y; yy < hi.y && *end; yy += h) {
        end += strcspn(end, "\n");
        if (*end) end++;
    }
    const int n = pe_highlight(from, (int)(end - from), v->model, spans, MAX_SPANS);
    int k = 0;
    for (; p <= end; line++, y += h) {
        const char *stop = p + strcspn(p, "\n");
        char number[16];
        snprintf(number, sizeof number, "%d", line);
        ImDrawList_AddText_Vec2(dl, (ImVec2_c){lo.x - 8 - width_of(number, number + strlen(number)), y}, ui_color32(UI_DIM), number, NULL);
        ImDrawList_PushClipRect(dl, lo, hi, true);
        f32 x = origin.x;
        for (const char *q = p; q < stop;) {
            while (k < n && from + spans[k].start < q) k++;
            const char *a = k < n ? from + spans[k].start : stop, *b;
            ImU32 color = ui_color32(UI_TEXT);
            if (a > q) b = MIN(a, stop);
            else {
                b = a + spans[k].len;
                color = ui_color32((UiColor)((int)UI_HL_FIRST + (int)spans[k].style));
            }
            ImDrawList_AddText_Vec2(dl, (ImVec2_c){x, y}, color, q, b);
            x += width_of(q, b);
            q = b;
        }
        ImDrawList_PopClipRect(dl);
        if (!*stop) break;
        p = stop + 1;
        if (p == end && *p) break;
    }
    ImDrawList_PopClipRect(dl);
}

static void underline(const PeDiags *d, UiColor c, ImVec2_c origin, ImVec2_c lo, ImVec2_c hi, const char **tip) {
    ImDrawList *dl = igGetWindowDrawList();
    const f32 h = igGetFontSize();
    ImDrawList_PushClipRect(dl, lo, hi, true);
    for (int i = 0; i < d->n; i++) {
        const PeDiag *m = &d->items[i];
        if (m->line < 1) continue;
        const char *p = line_start(m->line);
        const int len = (int)strcspn(p, "\n");
        int a = m->col > 0 ? m->col - 1 : 0, b = a + (m->len > 0 ? m->len : 1);
        a = MIN(a, len);
        b = MIN(b, len);
        const f32 x0 = origin.x + width_of(p, p + a);
        f32 x1 = origin.x + width_of(p, p + b);
        if (x1 < x0 + 6) x1 = x0 + 6; /* a missing piece still needs a mark */
        const f32 y = origin.y + (f32)m->line * h;
        ImDrawList_AddLine(dl, (ImVec2_c){x0, y}, (ImVec2_c){x1, y}, ui_color32(c), 2, 0);
        if (igIsMouseHoveringRect((ImVec2_c){x0, y - h}, (ImVec2_c){x1, y + 2}, false)) *tip = m->msg;
    }
    ImDrawList_PopClipRect(dl);
}

static bool active;
bool pe_editor_active(void) { return active; }

/* Signs that take several taps to reach on a phone's own keyboard. They are drawn, not widgets,
 * because a widget would take the keyboard away from the text. */
static const char KEYS[] = "=+-*/^()_.";
static ImVec2_c keys_at, keys_size; /* empty while they are not shown */

static void draw_keys(ImVec2_c at, ImVec2_c size) {
    ImDrawList *dl = igGetWindowDrawList();
    const int n = (int)strlen(KEYS);
    const f32 each = size.x / (f32)n;
    keys_at = at;
    keys_size = size;
    for (int i = 0; i < n; i++) {
        const ImVec2_c a = {at.x + (f32)i * each + 1.5f, at.y}, b = {a.x + each - 3, at.y + size.y};
        const f32 w = width_of(KEYS + i, KEYS + i + 1);
        ImDrawList_AddRectFilled(dl, a, b, ui_color32(UI_FIELD), 4, 0);
        ImDrawList_AddRect(dl, a, b, ui_color32(UI_LINE), 4, 1, 0);
        ImDrawList_AddText_Vec2(dl, (ImVec2_c){(a.x + b.x - w) / 2, (a.y + b.y - igGetFontSize()) / 2}, ui_color32(UI_TEXT), KEYS + i, KEYS + i + 1);
    }
}

bool pe_editor_key(f32 x, f32 y, bool type) {
    if (keys_size.x <= 0 || x < keys_at.x || x >= keys_at.x + keys_size.x || y < keys_at.y || y > keys_at.y + keys_size.y) return false;
    if (type) ImGuiIO_AddInputCharacter(igGetIO_Nil(), (u32)KEYS[(int)((x - keys_at.x) / keys_size.x * (f32)strlen(KEYS))]);
    return true;
}
void pe_editor_hidden(PeSession *s) {
    pe_editor_flush(s); /* the last letters may not have been checked yet */
    active = false;
    keys_size.x = 0;
}

bool pe_editor_draw(PeSession *s) {
    const ImGuiStyle *style = igGetStyle();
    igPushFont(ui_font_mono, 0);
    const f32 gutter = width_of(ui_compact() ? "00" : "0000", (const char *)NULL) + 14;
    const ImVec2_c at = igGetCursorScreenPos(), room = igGetContentRegionAvail();
    const bool keys = active && ui_compact() && pe_fingers_used();
    const f32 row = keys ? igGetFrameHeight() + 6 : 0;
    const ImVec2_c size = {room.x - gutter, MAX(room.y - row, 60)};
    if (keys) draw_keys((ImVec2_c){at.x, at.y + size.y + 6}, (ImVec2_c){room.x, row - 6});
    else keys_size.x = 0;
    const ImVec2_c a = {at.x + gutter, at.y}, b = {a.x + size.x, a.y + size.y};
    ImDrawList_AddRectFilled(igGetWindowDrawList(), at, b, ui_color32(UI_FIELD), style->FrameRounding, 0);

    igSetCursorScreenPos(a);
    if (focus_next && !igIsMouseDown_Nil(ImGuiMouseButton_Left)) { /* a click still in progress would take focus back */
        igSetKeyboardFocusHere(0);
        focus_next = false;
    }
    const ImGuiID id = igGetID_Str("##model");
    if (reload_next && igGetActiveID() == id) ImGuiInputTextState_ReloadUserBufAndMoveToEnd(igGetInputTextState(id));
    reload_next = false;
    igPushStyleColor_Vec4(ImGuiCol_Text, (ImVec4_c){0, 0, 0, 0});
    igPushStyleColor_Vec4(ImGuiCol_FrameBg, (ImVec4_c){0, 0, 0, 0});
    const bool changed = igInputTextMultiline("##model", text, sizeof text, size, ImGuiInputTextFlags_CallbackAlways, on_edit, NULL);
    igPopStyleColor(2);
    active = igGetActiveID() == id;
    const bool hovered = igIsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

    /* The text lives in a child window of its own; follow its scrolling. */
    ImVec2_c origin = {a.x + style->FramePadding.x, a.y + style->FramePadding.y}, hi = b;
    const ImGuiWindow *here = igGetCurrentWindow();
    for (int i = 0; i < here->DC.ChildWindows.Size; i++) {
        const ImGuiWindow *w = here->DC.ChildWindows.Data[i];
        if (w->ChildId != id) continue;
        origin.y -= w->Scroll.y;
        hi.x -= w->ScrollbarSizes.x;
    }
    if (igGetActiveID() == id) origin.x -= igGetInputTextState(id)->Scroll.x;

    PeView v;
    pe_session_view(s, &v);
    draw_text(&v, origin, a, hi, gutter);
    const char *tip = NULL;
    if (!dirty && !changed) { /* positions only match the text that was checked */
        underline(v.hints, UI_WARN, origin, a, hi, &tip);
        underline(v.errors, UI_ERROR, origin, a, hi, &tip);
    }
    igPopFont();
    if (tip && hovered && igBeginTooltip()) {
        igPushTextWrapPos(igGetFontSize() * 28);
        igTextUnformatted(tip, NULL);
        igPopTextWrapPos();
        igEndTooltip();
    }

    if (changed) {
        dirty = true;
        changed_at = SDL_GetTicks();
    }
    if (dirty && SDL_GetTicks() - changed_at >= CHECK_AFTER_MS) pe_editor_flush(s);
    return changed;
}
