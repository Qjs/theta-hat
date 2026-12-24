#pragma once

#include "core/diag.h"
#include "core/lang.h"
#include "core/number.h"
#include "q_util.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { PE_MAX_FILE = 8 * 1024 * 1024, PE_MAX_ROWS = 10000, PE_MAX_COLUMNS = 256 };

typedef enum { PE_CELL_NUM, PE_CELL_BLANK, PE_CELL_TEXT, PE_CELL_BELOW, PE_CELL_ABOVE } PeCellKind;

typedef struct {
    PeCellKind kind;
    f64 num;  /* NUM, BELOW (<num) and ABOVE (>num) */
    int text; /* offset of the cell's text in the pool */
} PeCell;

typedef struct {
    char delim;             /* ',', ';', '\t', or 0 to detect */
    bool decimal_comma;
    bool first_row_is_data; /* there is no header row */
} PeCsvOptions;

/* One file, exactly as read. Cells are stored by row. */
typedef struct {
    int ncol, nrow;
    char (*names)[PE_NAME_CAP]; /* usable in a model, or "run" */
    char (*original_names)[128];
    PeCell *cells;
    int *row_line; /* line in the file where each row starts */
    char *pool;
    char delim;
    bool looks_headerless, has_decimal_commas;
    int dropped_cols, dropped_rows; /* completely empty ones */
} PeRawTable;

/* Read a whole file. On failure the table is empty and the messages say why. */
bool pe_csv_read(const void *bytes, size_t len, const char *file, const PeCsvOptions *o, PeRawTable *out, PeDiags *d);
void pe_raw_free(PeRawTable *t);

/* A copy with \n line ends and "?" for bytes that are not UTF-8. It has room for a terminator after the
 * *out_len bytes, but none is written. Caller frees; NULL without memory. */
char *pe_clean_text(const u8 *s, size_t len, size_t *out_len);

/* Kind and value of one cell's text. */
PeCellKind pe_cell_parse(const char *text, bool decimal_comma, f64 *num);

/* Turn any label into a usable name; fallback is used when nothing is left of it. */
void pe_name_adjust(const char *label, const char *fallback, char out[PE_NAME_CAP]);

#ifdef __cplusplus
}
#endif
