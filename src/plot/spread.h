#pragma once

#include "q_util.h"
#include "session.h"

/* A histogram of the measurements of one equation, with the distribution that each compared fit gives
 * them. It fills the rest of the current window. v must have data. */
void pe_spread_draw(const PeView *v, int eq);
