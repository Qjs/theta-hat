#ifndef PE_UI_DATA_PANE_H
#define PE_UI_DATA_PANE_H

#include "session.h"

bool pe_data_pane_draw(PeSession *s);         /* true when the user changed the data */
void pe_data_pane_show(int row, int col);     /* scroll to a cell; both count from 1 */

/* Files to import: add each, then open the preview. bytes as in pe_import_add. */
void pe_import_file(const char *name, const void *bytes, size_t len);
void pe_import_offer(void);
bool pe_import_open(void);
bool pe_import_draw(PeSession *s); /* the preview; true when data was imported */

#endif
