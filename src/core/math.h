#pragma once

#include "core/lang.h"
#include "q_util.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Places an expression as printed mathematics: fractions, powers, roots and subscripts. It draws
 * nothing. Lengths are in the unit of the size asked for, y grows downwards, and y = 0 is the line
 * the text stands on. */

typedef enum { PE_MATH_ROMAN, PE_MATH_ITALIC, PE_MATH_TALL, PE_MATH_TALLEST, PE_MATH_FONTS } PeMathFont;

typedef struct {
    bool rule;     /* a filled line of width w and height size, centred on y */
    PeMathFont font;
    f32 x, y, w, size; /* text: size of one em */
    char text[PE_NAME_CAP]; /* UTF-8 */
} PeMathItem;

typedef struct {
    PeMathItem *items;
    int n, cap;
    f32 w, up, down; /* extent above and below y = 0 */
} PeMath;

/* Width of a text. */
typedef struct {
    f32 (*width)(void *user, PeMathFont font, f32 size, const char *text);
    void *user;
} PeMathMeasure;

/* Lays out "name = expression", or "∂name/∂by = expression" when by is given. values holds for each
 * name of the program a number to show in its place, or is NULL; an empty text keeps the name.
 * False without memory or when the expression is nested too deeply to read; *out is then empty.
 * Free *out with pe_math_free; start from a zeroed one. */
bool pe_math_equation(PeMath *out, const PeMathMeasure *measure, f32 size, const char *name, const char *by,
                      const PeProgram *p, int node, const char (*values)[PE_NAME_CAP]);
void pe_math_free(PeMath *m);

#ifdef __cplusplus
}
#endif
