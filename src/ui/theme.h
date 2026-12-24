#pragma once

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "cimplot.h"
#include "q_util.h"

typedef enum {
    UI_TEXT, UI_DIM, UI_ACCENT, UI_ERROR, UI_WARN, UI_OK, UI_PANEL, UI_FIELD, UI_LINE,
    UI_HL_FIRST, /* one per PeHighlight, in the same order */
    UI_COLOR_COUNT = UI_HL_FIRST + 9
} UiColor;

ImVec4_c ui_color(UiColor c);
ImU32 ui_color32(UiColor c);
ImVec4_c ui_series_color(int i); /* neighbours are distinct for colour-blind readers; repeats after 8 */

/* Load fonts and colours. Call once after creating the contexts, then ui_theme_set to switch. */
void ui_theme_init(f32 scale);
void ui_theme_set(bool dark);
bool ui_theme_is_dark(void);
/* Larger text and targets for fingers. Takes effect with the next frame. */
void ui_theme_compact(bool on);
bool ui_compact(void);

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
bool ui_pane_begin(const char *title, f32 width, f32 height);
void ui_pane_end(void);
void ui_same_line(void);
/* Stay on this line if width more pixels fit, gap away from the last item, or else begin a new one. */
void ui_flow(f32 width, f32 gap);
/* The same for a button with this label. */
void ui_flow_button(const char *label);
/* A width in letters, but never more than the window has. */
f32 ui_fit_width(f32 letters);
/* Space around the text of a table cell that can be edited. */
ImVec2_c ui_cell_padding(void);
