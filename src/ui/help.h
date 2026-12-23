#ifndef PE_UI_HELP_H
#define PE_UI_HELP_H

#include "core/diag.h"
#include "ui/theme.h"

void pe_help_open(const char *topic); /* a heading's anchor in help/, such as "header-row" */
void pe_help_draw(void);              /* once per frame; extra calls do nothing */

/* List messages, each with a link to the help that explains it. Returns the message clicked, or
 * -1. prefix, such as "Line", is put before messages with a location and makes them clickable. */
int pe_help_messages(const PeDiags *d, UiColor c, const char *prefix);

#endif
