#ifndef PE_UI_THEME_H
#define PE_UI_THEME_H

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "cimplot.h"

typedef enum {
    UI_TEXT, UI_DIM, UI_ACCENT, UI_ERROR, UI_WARN, UI_OK, UI_PANEL, UI_FIELD, UI_LINE,
    UI_HL_FIRST, /* one per PeHighlight, in the same order */
    UI_COLOR_COUNT = UI_HL_FIRST + 9
} UiColor;

ImVec4_c ui_color(UiColor c);
ImU32 ui_color32(UiColor c);
ImVec4_c ui_series_color(int i); /* neighbours are distinct for colour-blind readers; repeats after 8 */

/* Load fonts and colours. Call once after creating the contexts, then ui_theme_set to switch. */
void ui_theme_init(float scale);
void ui_theme_set(bool dark);
bool ui_theme_is_dark(void);

extern ImFont *ui_font_body, *ui_font_title, *ui_font_mono;

/* ---- small pieces used by every pane ---- */

/* Text that wraps and is never read as a format. */
void ui_text(UiColor c, const char *text);
/* The same, as a link: underlined on hover. True when clicked. */
bool ui_link(UiColor c, const char *text);
bool ui_link_behavior(UiColor c); /* make the text just drawn a link */
bool ui_primary_button(const char *label);
/* Did the user press Escape in this dialog, and not to leave a field or list inside it? */
bool ui_escape(void);
/* A pane with a heading. Always call ui_pane_end. */
bool ui_pane_begin(const char *title, float width, float height);
void ui_pane_end(void);
void ui_same_line(void);

#endif
