#include "ui/math.h"
#include "q_util.h"
#include "ui/theme.h"

#include <math.h>

extern const u8 pe_font_math_roman[], pe_font_math_italic[], pe_font_math_tall[], pe_font_math_tallest[];
extern const u32 pe_font_math_roman_size, pe_font_math_italic_size, pe_font_math_tall_size, pe_font_math_tallest_size;

static ImFont *fonts[PE_MATH_FONTS];
/* Height of a line in em, from each font's hhea table. Dear ImGui sizes a font by its line. */
static const f32 LINE_EM[PE_MATH_FONTS] = {1.175f, 0.935f, 2.222f, 3.0f};

void ui_math_init(void) {
    const u8 *const data[] = {pe_font_math_roman, pe_font_math_italic, pe_font_math_tall, pe_font_math_tallest};
    const u32 size[] = {pe_font_math_roman_size, pe_font_math_italic_size, pe_font_math_tall_size, pe_font_math_tallest_size};
    for (int i = 0; i < PE_MATH_FONTS; i++) {
        ImFontConfig *cfg = ImFontConfig_ImFontConfig();
        cfg->FontDataOwnedByAtlas = false;
        fonts[i] = ImFontAtlas_AddFontFromMemoryTTF(igGetIO_Nil()->Fonts, (void *)(size_t)data[i], (int)size[i], 0, cfg, NULL);
        ImFontConfig_destroy(cfg);
    }
}

static f32 width(void *user, PeMathFont font, f32 size, const char *text) {
    (void)user;
    return ImFont_CalcTextSizeA(fonts[font], size * LINE_EM[font], INFINITY, 0, text, NULL, NULL).x;
}
const PeMathMeasure ui_math_measure = {width, NULL};

f32 ui_math_size(void) { return igGetFontSize() * 1.2f; }

static void draw_items(const PeMathItem *items, int n, ImVec2_c at, f32 base, ImU32 color) {
    ImDrawList *d = igGetWindowDrawList();
    for (int i = 0; i < n; i++) {
        const PeMathItem *t = &items[i];
        const f32 x = at.x + t->x, y = base + t->y;
        if (t->rule) {
            const f32 high = fmaxf(1, roundf(t->size)), top = roundf(y - high / 2), left = roundf(x);
            ImDrawList_AddRectFilled(d, (ImVec2_c){left, top}, (ImVec2_c){left + fmaxf(1, roundf(t->w)), top + high}, color, 0, 0);
            continue;
        }
        const f32 size = t->size * LINE_EM[t->font];
        const ImFontBaked *baked = ImFont_GetFontBaked(fonts[t->font], size, -1.0f);
        const ImVec2_c pos = {roundf(x), roundf(y - baked->Ascent * size / baked->Size)};
        ImDrawList_AddText_FontPtr(d, fonts[t->font], size, pos, color, t->text, NULL, 0, NULL);
    }
}

void ui_math(const PeMath *m) {
    const ImVec2_c at = igGetCursorScreenPos();
    igDummy((ImVec2_c){ceilf(m->w), ceilf(m->up + m->down)});
    if (igIsItemVisible()) draw_items(m->items, m->n, at, roundf(at.y + m->up), ui_color32(UI_TEXT));
}

/* The numbers are those that assets/logo/make.py prints, so that this looks like the icon. */
void ui_logo(f32 side, f32 line) {
    ImVec2_c at = igGetCursorScreenPos();
    const f32 em = 0.8125f * side, x = 0.2981f * side;
    const PeMathItem mark[] = {
        {.font = PE_MATH_ITALIC, .x = x, .size = em, .text = "\xCE\xB8"},
        {.font = PE_MATH_ROMAN, .x = x + 0.0681f * em, .y = -0.2639f * em, .size = em, .text = "^"},
    };
    line = fmaxf(line, side);
    igDummy((ImVec2_c){side, line});
    at.y += floorf((line - side) / 2);
    if (!igIsItemVisible()) return;
    ImDrawList_AddRectFilled(igGetWindowDrawList(), at, (ImVec2_c){at.x + side, at.y + side}, igGetColorU32_Vec4((ImVec4_c){0.106f, 0.380f, 0.788f, 1}),
                             0.2188f * side, 0);
    draw_items(mark, ARRAY_LEN(mark), at, roundf(at.y + 0.8851f * side), igGetColorU32_Vec4((ImVec4_c){1, 1, 1, 1}));
}
