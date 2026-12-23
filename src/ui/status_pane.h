#ifndef PE_UI_STATUS_PANE_H
#define PE_UI_STATUS_PANE_H

#include "session.h"

/* Model check, data problems, fit controls and how the last fit went. */
void pe_status_pane_draw(PeSession *s);
void pe_status_fit(PeSession *s); /* start a fit if possible */

#endif
