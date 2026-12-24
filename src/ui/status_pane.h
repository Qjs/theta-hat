#pragma once

#include "session.h"

/* Model check, data problems, fit controls and how the last fit went. */
void pe_status_pane_draw(PeSession *s);
/* The button that fits, and beside it why it cannot or how it went. */
void pe_status_fit_line(PeSession *s);
void pe_status_fit(PeSession *s); /* start a fit if possible */
