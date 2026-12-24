#include "ui/theme.h"
#include "q_util.h"

#include <math.h>

extern const u8 pe_font_body[], pe_font_title[], pe_font_mono[];
extern const u32 pe_font_body_size, pe_font_title_size, pe_font_mono_size;

ImFont *ui_font_body, *ui_font_title, *ui_font_mono;
static bool dark_now, compact_now;

#define RGB(hex) {(f32)((hex) >> 16 & 255) / 255.0f, (f32)((hex) >> 8 & 255) / 255.0f, (f32)((hex) & 255) / 255.0f, 1.0f}

static const ImVec4_c COLORS[2][UI_COLOR_COUNT] = {
    { /* light */
     [UI_TEXT] = RGB(0x1F2328), [UI_DIM] = RGB(0x5F6873), [UI_ACCENT] = RGB(0x0B62C4), [UI_ERROR] = RGB(0xB42318),
     [UI_WARN] = RGB(0x8A5300), [UI_OK] = RGB(0x1A7A3C), [UI_PANEL] = RGB(0xF4F5F7), [UI_FIELD] = RGB(0xFFFFFF),
     [UI_LINE] = RGB(0xD3D8DE),
     /* comment, keyword, function, number, input, parameter, fixed, equation, output */
     [UI_HL_FIRST] = RGB(0x6E7781), RGB(0x8A2FB0), RGB(0x5B4BC4), RGB(0x7A4E00), RGB(0x0B62C4), RGB(0xB3400E), RGB(0x7A4E00),
     RGB(0x1F2328), RGB(0x1A7A3C)},
    { /* dark */
     [UI_TEXT] = RGB(0xE4E8ED), [UI_DIM] = RGB(0x9BA5B1), [UI_ACCENT] = RGB(0x6CB2FF), [UI_ERROR] = RGB(0xFF8A80),
     [UI_WARN] = RGB(0xF2BE5C), [UI_OK] = RGB(0x6FD08C), [UI_PANEL] = RGB(0x1B1E23), [UI_FIELD] = RGB(0x121417),
     [UI_LINE] = RGB(0x363C44),
     [UI_HL_FIRST] = RGB(0x8A939E), RGB(0xD9A0F5), RGB(0xB0A6FF), RGB(0xE8C27A), RGB(0x7DBBFF), RGB(0xFFA57A), RGB(0xE8C27A),
     RGB(0xE4E8ED), RGB(0x7FDB9A)},
};

ImVec4_c ui_color(UiColor c) { return COLORS[dark_now][c]; }
ImU32 ui_color32(UiColor c) { return igGetColorU32_Vec4(ui_color(c)); }
bool ui_theme_is_dark(void) { return dark_now; }

ImVec4_c ui_series_color(int i) {
    static const ImVec4_c light[8] = {RGB(0x257DE0), RGB(0xF47230), RGB(0x00B894), RGB(0xF2A600),
                                      RGB(0xEE7FAC), RGB(0x008A17), RGB(0x6A4CE2), RGB(0xEC4647)};
    static const ImVec4_c dark[8] = {RGB(0x338CED), RGB(0xE76624), RGB(0x00A888), RGB(0xD28E05),
                                      RGB(0xE24D8B), RGB(0x0AAC23), RGB(0x9887EF), RGB(0xEB6263)};
    return (dark_now ? dark : light)[i % 8];
}

static ImVec4_c fade(ImVec4_c c, f32 a) {
    c.w = a;
    return c;
}

void ui_theme_set(bool dark) {
    dark_now = dark;
    ImGuiStyle *s = igGetStyle();
    if (dark) igStyleColorsDark(s);
    else igStyleColorsLight(s);
    ImVec4_c *c = s->Colors;
    const ImVec4_c accent = ui_color(UI_ACCENT), line = ui_color(UI_LINE), field = ui_color(UI_FIELD);
    c[ImGuiCol_Text] = ui_color(UI_TEXT);
    c[ImGuiCol_TextDisabled] = ui_color(UI_DIM);
    c[ImGuiCol_WindowBg] = c[ImGuiCol_MenuBarBg] = ui_color(UI_PANEL);
    c[ImGuiCol_ChildBg] = (ImVec4_c){0, 0, 0, 0};
    c[ImGuiCol_PopupBg] = field;
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = c[ImGuiCol_TableBorderLight] = c[ImGuiCol_TableBorderStrong] = line;
    c[ImGuiCol_FrameBg] = field;
    c[ImGuiCol_FrameBgHovered] = fade(accent, 0.12f);
    c[ImGuiCol_FrameBgActive] = fade(accent, 0.18f);
    c[ImGuiCol_Button] = field;
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_HeaderHovered] = fade(accent, 0.18f);
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = fade(accent, 0.30f);
    c[ImGuiCol_Header] = fade(accent, 0.12f);
    c[ImGuiCol_Tab] = (ImVec4_c){0, 0, 0, 0};
    c[ImGuiCol_TabHovered] = fade(accent, 0.18f);
    c[ImGuiCol_TabSelected] = field;
    c[ImGuiCol_TabSelectedOverline] = accent;
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = accent;
    c[ImGuiCol_TextSelectedBg] = fade(accent, 0.28f);
    c[ImGuiCol_InputTextCursor] = ui_color(UI_TEXT);
    c[ImGuiCol_TextLink] = accent;
    c[ImGuiCol_NavCursor] = accent;
    c[ImGuiCol_TableHeaderBg] = ui_color(UI_PANEL);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = ui_color(UI_PANEL);

    ImPlotStyle *p = ImPlot_GetStyle();
    if (dark) ImPlot_StyleColorsDark(p);
    else ImPlot_StyleColorsLight(p);
    p->FitPadding = (ImVec2_c){0.03f, 0.06f};
    p->PlotPadding = (ImVec2_c){6, 6};
    p->Colors[ImPlotCol_FrameBg] = (ImVec4_c){0, 0, 0, 0};
    p->Colors[ImPlotCol_PlotBg] = field;
    p->Colors[ImPlotCol_PlotBorder] = line;
    p->Colors[ImPlotCol_LegendBg] = fade(field, 0.9f);
    p->Colors[ImPlotCol_LegendBorder] = line;
}

/* more: add only the characters the font before it lacks. */
static ImFont *font(const u8 *data, u32 size, bool more) {
    ImFontConfig *cfg = ImFontConfig_ImFontConfig();
    cfg->FontDataOwnedByAtlas = false;
    cfg->MergeMode = more;
    ImFont *f = ImFontAtlas_AddFontFromMemoryTTF(igGetIO_Nil()->Fonts, (void *)(size_t)data, (int)size, 0, cfg, NULL);
    ImFontConfig_destroy(cfg);
    return f;
}

static void sizes(bool compact) {
    ImGuiStyle *s = igGetStyle();
    const f32 k = s->FontScaleDpi;
    s->FramePadding = compact ? (ImVec2_c){floorf(11 * k), floorf(9 * k)} : (ImVec2_c){floorf(8 * k), floorf(5 * k)};
    s->ItemSpacing = compact ? (ImVec2_c){floorf(8 * k), floorf(8 * k)} : (ImVec2_c){floorf(8 * k), floorf(6 * k)};
    s->CellPadding = (ImVec2_c){floorf(6 * k), floorf(3 * k)};
    s->TouchExtraPadding = compact ? (ImVec2_c){floorf(3 * k), floorf(3 * k)} : (ImVec2_c){0, 0};
    s->ScrollbarSize = compact ? floorf(7 * k) : floorf(13 * k); /* a finger scrolls by swiping, so this only shows the place */
}

void ui_theme_init(f32 scale) {
    ui_font_body = font(pe_font_body, pe_font_body_size, false);
    font(pe_font_title, pe_font_title_size, true); /* the body font has no plus-minus sign */
    ui_font_title = font(pe_font_title, pe_font_title_size, false);
    ui_font_mono = font(pe_font_mono, pe_font_mono_size, false);
    ImGuiStyle *s = igGetStyle();
    s->FontSizeBase = 15.0f;
    s->WindowRounding = s->ChildRounding = 0;
    s->FrameRounding = s->PopupRounding = s->TabRounding = s->GrabRounding = 4;
    s->FrameBorderSize = 1;
    s->WindowBorderSize = 0;
    s->WindowPadding = (ImVec2_c){10, 8};
    ImGuiStyle_ScaleAllSizes(s, scale);
    s->FontScaleDpi = scale;
    sizes(false);
}

void ui_theme_compact(bool on) {
    if (on == compact_now) return;
    compact_now = on;
    sizes(on);
    igGetStyle()->_NextFrameFontSizeBase = on ? 16.0f : 15.0f;
}
bool ui_compact(void) { return compact_now; }

/* ---- pieces ------------------------------------------------------------------ */

void ui_text(UiColor c, const char *text) {
    igPushStyleColor_Vec4(ImGuiCol_Text, ui_color(c));
    igPushTextWrapPos(0);
    igTextUnformatted(text, NULL);
    igPopTextWrapPos();
    igPopStyleColor(1);
}

bool ui_link(UiColor c, const char *text) {
    ui_text(c, text);
    return ui_link_behavior(c);
}

bool ui_link_behavior(UiColor c) {
    if (!igIsItemHovered(0)) return false;
    const ImVec2_c a = igGetItemRectMin(), b = igGetItemRectMax();
    ImDrawList_AddLine(igGetWindowDrawList(), (ImVec2_c){a.x, b.y}, b, ui_color32(c), 1, 0);
    igSetMouseCursor(ImGuiMouseCursor_Hand);
    return igIsItemClicked(ImGuiMouseButton_Left);
}

bool ui_primary_button(const char *label) {
    const ImVec4_c a = ui_color(UI_ACCENT);
    igPushStyleColor_Vec4(ImGuiCol_Button, a);
    igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, fade(a, 0.85f));
    igPushStyleColor_Vec4(ImGuiCol_ButtonActive, fade(a, 0.7f));
    igPushStyleColor_Vec4(ImGuiCol_Text, dark_now ? (ImVec4_c)RGB(0x0B1622) : (ImVec4_c)RGB(0xFFFFFF));
    const bool pressed = igButton(label, (ImVec2_c){0, 0});
    igPopStyleColor(4);
    return pressed;
}

bool ui_escape(void) {
    static int busy_frame = -10; /* Escape first leaves a field, which is no longer active by now */
    if (igIsAnyItemActive()) busy_frame = igGetFrameCount();
    return igIsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows | ImGuiFocusedFlags_NoPopupHierarchy) &&
           igIsKeyPressed_Bool(ImGuiKey_Escape, false) && igGetFrameCount() - busy_frame > 1;
}

bool ui_pane_begin(const char *title, f32 width, f32 height) {
    const bool open = igBeginChild_Str(title, (ImVec2_c){width, height}, ImGuiChildFlags_Borders, 0);
    if (compact_now) return open; /* the tab at the bottom names it */
    igPushFont(ui_font_title, 0);
    igTextUnformatted(title, NULL);
    igPopFont();
    return open;
}

void ui_pane_end(void) { igEndChild(); }
void ui_same_line(void) { igSameLine(0, -1); }

void ui_flow(f32 width, f32 gap) {
    const f32 right = igGetContentRegionAvail().x + igGetCursorPosX(); /* on a new line, so the whole width */
    igSameLine(0, gap);
    if (igGetCursorPosX() + width > right) igNewLine();
}
void ui_flow_button(const char *label) {
    ui_flow(igCalcTextSize(label, NULL, true, -1).x + 2 * igGetStyle()->FramePadding.x, -1);
}
f32 ui_fit_width(f32 letters) { return MIN(letters * igGetFontSize(), igGetMainViewport()->WorkSize.x - 2 * igGetFontSize()); }
ImVec2_c ui_cell_padding(void) { return compact_now ? (ImVec2_c){2, 8} : (ImVec2_c){2, 2}; }
