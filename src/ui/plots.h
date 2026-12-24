#pragma once

#include "session.h"

void pe_plots_draw(PeSession *s);
bool pe_plots_busy(void); /* bands are still being worked out, so another frame is needed */
