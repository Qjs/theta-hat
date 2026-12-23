#pragma once

#include "q_util.h"
#include "session.h"

/* A value and its standard error: "4.012 ± 0.071". The error has two significant digits and the
 * value as many decimals. Very large or small values share an exponent: "3.100e+10 ± 0.042e+10". */
void pe_format_estimate(f64 value, f64 se, char *out, size_t cap);

/* The result as text to read. Intervals appear only when the fit supports them; otherwise the text
 * says why not. At most max_points measurements are listed with their predictions, and the text
 * says how many were left out. alone adds the model, how the fit went and its warnings, for a file
 * read by itself. Caller frees; NULL without results or memory. */
char *pe_report(const PeSession *s, bool alone, int max_points);
