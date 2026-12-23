#ifndef PE_PLATFORM_FILES_H
#define PE_PLATFORM_FILES_H

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>

/* Files and the clipboard, in the browser and on the desktop. Nothing is ever uploaded. */
void pe_files_init(SDL_Window *window); /* after the UI context exists */
void pe_files_open(void);               /* results arrive through pe_app_file */
void pe_files_save(const char *name, const char *text);
bool pe_files_event(const SDL_Event *e); /* true when the event was about files */

/* Given by the application. bytes is NULL for a file that was not read: it is larger than the
 * limit (len is then its size) or could not be opened (len 0). */
void pe_app_file(const char *name, const void *bytes, size_t len);
void pe_app_files_done(void); /* the last of a group has arrived */
void pe_app_pasted_text(const char *utf8); /* pasted while no text field was active */

#endif
