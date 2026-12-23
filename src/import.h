#ifndef PE_IMPORT_H
#define PE_IMPORT_H

#include "session.h"

enum { PE_MAX_FILES = 32 };

typedef struct {
    char name[128];
    void *bytes; /* NULL when it was not read */
    size_t len;
    PeRawTable raw;
    bool ok;
} PeImportFile;

/* Files waiting for the user's decision. Start from {0}. */
typedef struct {
    PeImportFile files[PE_MAX_FILES];
    int n, not_taken; /* files beyond the limit */
    PeCsvOptions options;
    bool append;
    char (*names)[PE_NAME_CAP]; /* typed names, used when options.first_row_is_data */
    int nnames;
    PeDiags problems; /* any of these prevents importing */
    PeDiags notes;    /* worth knowing, harmless */
} PeImport;

/* bytes is copied. NULL means it was not read: too large when len is not 0, else unreadable. */
void pe_import_add(PeImport *im, const char *name, const void *bytes, size_t len);
/* Read everything again with the current options. Call after adding files or changing anything. */
void pe_import_check(PeImport *im, const PeTable *current);
bool pe_import_commit(PeImport *im, PeSession *s); /* false adds to problems and changes nothing */
void pe_import_clear(PeImport *im);

#endif
