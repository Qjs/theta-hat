#pragma once

#include "session.h"

/* Model check, data problems, fit controls and how the last fit went. */
void pe_status_pane_draw(PeSession *s);
void pe_status_fit(PeSession *s); /* start a fit if possible */
