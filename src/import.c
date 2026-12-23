#include "import.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void problem(PeImport *im, const char *help, const char *format, const char *name) {
    char msg[240];
    snprintf(msg, sizeof msg, format, name);
    pe_diag_add(&im->problems, 0, 0, 0, "%s", msg);
    pe_diag_help(&im->problems, help);
}

void pe_import_add(PeImport *im, const char *name, const void *bytes, size_t len) {
    if (im->n == PE_MAX_FILES) {
        im->not_taken++;
        return;
    }
    PeImportFile *f = &im->files[im->n++];
    memset(f, 0, sizeof *f);
    snprintf(f->name, sizeof f->name, "%s", name);
    f->len = len;
    if (!bytes) return;
    f->bytes = malloc(len + 1); /* never NULL for an empty file */
    if (f->bytes) memcpy(f->bytes, bytes, len);
    else f->len = 0;
}

/* Names for files without a header: kept while the number of columns stays the same. */
static void apply_names(PeImport *im) {
    const PeRawTable *first = NULL;
    for (int i = 0; i < im->n && !first; i++)
        if (im->files[i].ok) first = &im->files[i].raw;
    if (!first) return;
    if (im->nnames != first->ncol) {
        char(*names)[PE_NAME_CAP] = realloc(im->names, (size_t)first->ncol * sizeof *names);
        if (!names) {
            problem(im, "limits", "There is not enough memory for %s.", "the column names");
            return;
        }
        memcpy(names, first->names, (size_t)first->ncol * sizeof *names);
        im->names = names;
        im->nnames = first->ncol;
    }
    bool good = true;
    for (int c = 0; c < im->nnames; c++) {
        char usable[PE_NAME_CAP];
        pe_name_adjust(im->names[c], "", usable);
        if (!im->names[c][0] || strcmp(usable, im->names[c]) != 0) {
            problem(im, "header-row", "\"%s\" cannot be a column name. Use letters, digits and underscores, starting with a letter.",
                    im->names[c]);
            good = false;
        }
        for (int k = 0; k < c; k++) {
            if (!im->names[c][0] || strcmp(im->names[k], im->names[c]) != 0) continue;
            problem(im, "header-row", "Two columns are named %s.", im->names[c]);
            good = false;
            break;
        }
    }
    for (int i = 0; good && i < im->n; i++)
        if (im->files[i].ok && im->files[i].raw.ncol == im->nnames)
            memcpy(im->files[i].raw.names, im->names, (size_t)im->nnames * sizeof *im->names);
}

static void note_file(PeImport *im, const PeImportFile *f) {
    const PeRawTable *r = &f->raw;
    if (r->looks_headerless && !im->options.first_row_is_data) {
        pe_diag_add(&im->notes, 0, 0, 0, "The first row of %s looks like data. If it has no column names, turn on \"First row is data\".",
                    f->name);
        pe_diag_help(&im->notes, "header-row");
    }
    if (r->has_decimal_commas && !im->options.decimal_comma) {
        pe_diag_add(&im->notes, 0, 0, 0, "%s has values like 1,5. If these are decimal numbers, turn on \"Decimal comma\".", f->name);
        pe_diag_help(&im->notes, "decimal-commas");
    }
    if (r->dropped_cols || r->dropped_rows) {
        char cols[40] = "", rows[40] = "";
        if (r->dropped_cols) snprintf(cols, sizeof cols, "%d empty column%s", r->dropped_cols, r->dropped_cols == 1 ? "" : "s");
        if (r->dropped_rows) snprintf(rows, sizeof rows, "%d empty row%s", r->dropped_rows, r->dropped_rows == 1 ? "" : "s");
        pe_diag_add(&im->notes, 0, 0, 0, "Left out of %s: %s%s%s.", f->name, cols, cols[0] && rows[0] ? " and " : "", rows);
        pe_diag_help(&im->notes, "blanks");
    }
}

/* The files as one list, as the table wants them. */
static void collect(const PeImport *im, PeRawTable raw[PE_MAX_FILES], const char *names[PE_MAX_FILES]) {
    for (int i = 0; i < im->n; i++) {
        raw[i] = im->files[i].raw;
        names[i] = im->files[i].name;
    }
}

void pe_import_check(PeImport *im, const PeTable *current) {
    pe_diag_clear(&im->problems);
    pe_diag_clear(&im->notes);
    for (int i = 0; i < im->n; i++) {
        PeImportFile *f = &im->files[i];
        pe_raw_free(&f->raw);
        f->ok = false;
        if (f->bytes) f->ok = pe_csv_read(f->bytes, f->len, f->name, &im->options, &f->raw, &im->problems);
        else if (f->len) problem(im, "limits", "%s is larger than 8 MB.", f->name);
        else problem(im, "spreadsheets", "%s could not be read.", f->name);
    }
    if (im->not_taken) problem(im, "limits", "%s files can be loaded at a time. Load the others afterwards.", "Only 32");
    if (im->options.first_row_is_data) apply_names(im);
    for (int i = 0; i < im->n; i++)
        if (im->files[i].ok) note_file(im, &im->files[i]);
    if (im->problems.total || !im->n) return;

    PeRawTable raw[PE_MAX_FILES];
    const char *names[PE_MAX_FILES];
    collect(im, raw, names);
    PeTable t = *current; /* check_only leaves it alone */
    pe_table_import(&t, raw, names, im->n, &(PeImportOptions){im->append, true}, &im->problems);
}

bool pe_import_commit(PeImport *im, PeSession *s) {
    if (im->problems.total || !im->n) return false;
    PeRawTable raw[PE_MAX_FILES];
    const char *names[PE_MAX_FILES];
    collect(im, raw, names);
    if (!pe_session_import(s, raw, names, im->n, &(PeImportOptions){im->append, false}, &im->problems)) return false;
    pe_import_clear(im);
    return true;
}

void pe_import_clear(PeImport *im) {
    for (int i = 0; i < im->n; i++) {
        pe_raw_free(&im->files[i].raw);
        free(im->files[i].bytes);
    }
    free(im->names);
    memset(im, 0, sizeof *im);
}
