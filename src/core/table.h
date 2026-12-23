#ifndef PE_TABLE_H
#define PE_TABLE_H

#include "core/csv.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The data being fitted: one or more files combined, plus edits. Start from {0}. */
typedef struct {
    int ncol, nrow;
    char (*names)[PE_NAME_CAP];
    PeCell *cells;       /* by row */
    int *row_file;       /* index into files, or -1 for a typed row */
    int *row_line;       /* line in that file */
    char (*files)[128];
    int nfile;
    char *pool;
    int npool, cap_pool, cap_row;
} PeTable;

typedef struct {
    bool append;     /* add to the existing rows instead of replacing them */
    bool check_only; /* report problems but change nothing */
} PeImportOptions;

/* Combine files into dst. On failure dst is exactly as it was. */
bool pe_table_import(PeTable *dst, const PeRawTable *files, const char *const *file_names, int nfiles,
                     const PeImportOptions *o, PeDiags *d);
bool pe_table_set_cell(PeTable *t, int row, int col, const char *text);
int pe_table_add_row(PeTable *t); /* index of the new row, or -1 when full */
bool pe_table_delete_row(PeTable *t, int row);
bool pe_table_add_column(PeTable *t, const char *name);
void pe_table_free(PeTable *t);

/* "data.csv line 4" or "Row 4", for messages. */
void pe_table_where(const PeTable *t, int row, char *out, size_t cap);
int pe_table_column(const PeTable *t, const char *name); /* -1 when absent */
static inline const PeCell *pe_table_cell(const PeTable *t, int row, int col) { return &t->cells[row * t->ncol + col]; }
static inline const char *pe_table_text(const PeTable *t, int row, int col) { return t->pool + pe_table_cell(t, row, col)->text; }

#ifdef __cplusplus
}
#endif
#endif
