#pragma once

#include "core/math.h"
#include "q_util.h"

/* Load the mathematics fonts. Call once, after ui_theme_init. */
void ui_math_init(void);
/* How wide text is in these fonts, for pe_math_equation. */
extern const PeMathMeasure ui_math_measure;
/* Size of one em for formulas in the current font size. */
f32 ui_math_size(void);
/* Draw a formula as the next item. */
void ui_math(const PeMath *m);
/* Draw the logo, a theta with a hat, as the next item. It is a square with this side, centred in a
 * line of this height if that is more. */
void ui_logo(f32 side, f32 line);
