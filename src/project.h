#pragma once

#include "session.h"

/* A project file: the model, data, start values and settings as text, to continue later. Fits are
 * worked out again after opening; the estimates in the file are only compared with the new ones.
 * help/data-format.md describes the format for users. */
enum { PE_PROJECT_FORMAT = 1 };

/* A project that was read but not opened yet. Start from {0}. */
typedef struct {
    char *text;
    PeTable table;
    PeParamRow *rows; /* name, start, lo and hi */
    int nrow;
    PeSavedEstimate *saved;
    int nsaved;
    f64 level;
    PeBootOptions boot;
} PeProject;

/* Is this the name of a project file? */
bool pe_project_name(const char *file);
/* Read a whole file. bytes is NULL when it was not read, as for pe_import_add. On failure p is empty
 * and the messages say why. */
bool pe_project_read(PeProject *p, const char *file, const void *bytes, size_t len, PeDiags *d);
/* Replace everything in the session, and leave p empty. False without memory: then nothing changes. */
bool pe_project_open(PeProject *p, PeSession *s);
void pe_project_free(PeProject *p);

/* The session as a project file. Caller frees. NULL with a message when it cannot be saved. */
char *pe_project_write(const PeSession *s, PeDiags *d);
