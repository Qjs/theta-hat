#pragma once

#include "session.h"

/* Fill the rest of the pane with the model editor. True when the text changed. The session gets
 * the new text shortly after typing stops. */
bool pe_editor_draw(PeSession *s);
bool pe_editor_active(void);              /* is the user typing in it? */
void pe_editor_flush(PeSession *s);        /* hand over pending text now */
void pe_editor_reload(const PeSession *s); /* the session's text was replaced */
void pe_editor_jump(int line, int col);    /* focus and place the caret; both count from 1 */
