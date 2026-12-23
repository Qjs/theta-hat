#pragma once

#include "q_util.h"
#include "session.h"

/* One histogram of the refits for each parameter, side by side, in the current window. The curve is
 * the spread that the standard errors of the fit assume. v must have a bootstrap. */
void pe_refits_draw(const PeView *v);
