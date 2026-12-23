#include "core/table.h"
#include "q_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pe_table_free(PeTable *t) {
    free(t->names);
    free(t->cells);
    free(t->row_file);
    free(t->row_line);
    free(t->files);
    free(t->pool);
    memset(t, 0, sizeof *t);
}

int pe_table_column(const PeTable *t, const char *name) {
    for (int i = 0; i < t->ncol; i++)
        if (!strcmp(t->names[i], name)) return i;
    return -1;
}

void pe_table_where(const PeTable *t, int row, char *out, size_t cap) {
    if (t->row_file[row] >= 0) snprintf(out, cap, "%.60s line %d", t->files[t->row_file[row]], t->row_line[row]);
    else snprintf(out, cap, "Row %d", row + 1);
}

/* Offset of a copy of s, or -1 without memory. */
static int intern(PeTable *t, const char *s) {
    const size_t n = strlen(s) + 1;
    if ((size_t)(t->cap_pool - t->npool) < n) {
        const size_t cap = ((size_t)t->cap_pool + n) * 2;
        if (cap > BIT(30)) return -1;
        char *pool = realloc(t->pool, cap);
        if (!pool) return -1;
        t->pool = pool;
        t->cap_pool = (int)cap;
    }
    memcpy(t->pool + t->npool, s, n);
    t->npool += (int)n;
    return t->npool - (int)n;
}

static bool reserve_rows(PeTable *t, int rows) {
    if (rows <= t->cap_row) return true;
    int cap = t->cap_row ? t->cap_row * 2 : 64;
    cap = MAX(cap, rows);
    const size_t width = t->ncol ? (size_t)t->ncol : 1;
    PeCell *cells = realloc(t->cells, (size_t)cap * width * sizeof *cells);
    if (!cells) return false;
    t->cells = cells;
    int *file = realloc(t->row_file, (size_t)cap * sizeof *file);
    if (!file) return false;
    t->row_file = file;
    int *line = realloc(t->row_line, (size_t)cap * sizeof *line);
    if (!line) return false;
    t->row_line = line;
    t->cap_row = cap;
    return true;
}

static bool set_text(PeTable *t, int row, int col, const char *text) {
    const int at = intern(t, text);
    if (at < 0) return false;
    PeCell *c = &t->cells[row * t->ncol + col];
    c->text = at;
    c->num = 0;
    c->kind = pe_cell_parse(text, false, &c->num);
    return true;
}

bool pe_table_set_cell(PeTable *t, int row, int col, const char *text) {
    if (row < 0 || row >= t->nrow || col < 0 || col >= t->ncol) return false;
    char *copy = malloc(strlen(text) + 1);
    if (!copy) return false;
    while (*text == ' ' || *text == '\t') text++;
    strcpy(copy, text);
    size_t n = strlen(copy);
    while (n && (copy[n - 1] == ' ' || copy[n - 1] == '\t')) copy[--n] = 0;
    const bool ok = set_text(t, row, col, copy);
    free(copy);
    return ok;
}

int pe_table_add_row(PeTable *t) {
    if (t->nrow == PE_MAX_ROWS || !reserve_rows(t, t->nrow + 1)) return -1;
    const int row = t->nrow;
    for (int c = 0; c < t->ncol; c++)
        if (!set_text(t, row, c, "")) return -1;
    t->row_file[row] = -1;
    t->row_line[row] = 0;
    t->nrow++;
    return row;
}

bool pe_table_delete_row(PeTable *t, int row) {
    if (row < 0 || row >= t->nrow) return false;
    const size_t after = (size_t)(t->nrow - row - 1), wide = (size_t)t->ncol;
    memmove(t->cells + (size_t)row * wide, t->cells + (size_t)(row + 1) * wide, after * wide * sizeof *t->cells);
    memmove(t->row_file + row, t->row_file + row + 1, after * sizeof *t->row_file);
    memmove(t->row_line + row, t->row_line + row + 1, after * sizeof *t->row_line);
    t->nrow--;
    return true;
}

bool pe_table_add_column(PeTable *t, const char *name) {
    if ((!pe_name_valid(name) && strcmp(name, "run") != 0) || t->ncol == PE_MAX_COLUMNS || pe_table_column(t, name) >= 0) return false;
    const int blank = intern(t, "");
    if (blank < 0) return false;
    const int old = t->ncol, wide = old + 1, rows = t->cap_row ? t->cap_row : 1;
    char(*names)[PE_NAME_CAP] = realloc(t->names, (size_t)wide * sizeof *names);
    if (!names) return false;
    t->names = names;
    PeCell *cells = malloc((size_t)rows * (size_t)wide * sizeof *cells);
    if (!cells) return false;
    for (int r = 0; r < t->nrow; r++) {
        memcpy(cells + r * wide, t->cells + r * old, (size_t)old * sizeof *cells);
        cells[r * wide + old] = (PeCell){PE_CELL_BLANK, 0, blank};
    }
    free(t->cells);
    t->cells = cells;
    strcpy(t->names[old], name);
    t->ncol = wide;
    return true;
}

/* ---- import --------------------------------------------------------------- */

/* A source of rows: either the table already loaded or one new file. */
typedef struct {
    int ncol, nrow;
    char (*names)[PE_NAME_CAP];
    const PeCell *cells;
    const char *pool;
    const char *label;
} Source;

static int source_column(const Source *s, const char *name) {
    for (int i = 0; i < s->ncol; i++)
        if (!strcmp(s->names[i], name)) return i;
    return -1;
}

static void list_columns(const Source *s, char *out, size_t cap) {
    out[0] = 0;
    for (int i = 0; i < s->ncol; i++) {
        if (!strcmp(s->names[i], "run")) continue;
        const size_t n = strlen(out);
        if (n + strlen(s->names[i]) + 6 > cap) {
            strcpy(out + n, "...");
            return;
        }
        snprintf(out + n, cap - n, "%s%s", n ? ", " : "", s->names[i]);
    }
}

static bool same_columns(const Source *a, const Source *b) {
    int na = 0, nb = 0;
    for (int i = 0; i < b->ncol; i++) nb += strcmp(b->names[i], "run") != 0;
    for (int i = 0; i < a->ncol; i++) {
        if (!strcmp(a->names[i], "run")) continue;
        na++;
        if (source_column(b, a->names[i]) < 0) return false;
    }
    return na == nb;
}

/* The file's name without its folder and extension. */
static void run_label(const char *file, char out[PE_NAME_CAP]) {
    const char *s = file;
    for (const char *p = file; *p; p++)
        if (*p == '/' || *p == '\\') s = p + 1;
    const char *dot = strrchr(s, '.');
    size_t n = dot && dot != s ? (size_t)(dot - s) : strlen(s);
    if (n > PE_NAME_CAP - 8) {
        n = PE_NAME_CAP - 8;
        while (n && ((u8)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(out, s, n);
    out[n] = 0;
    if (!n) strcpy(out, "file");
}

static bool label_taken(const PeTable *t, char (*labels)[PE_NAME_CAP], int nlabel, const char *label) {
    for (int i = 0; i < nlabel; i++)
        if (!strcmp(labels[i], label)) return true;
    const int c = pe_table_column(t, "run");
    for (int r = 0; c >= 0 && r < t->nrow; r++)
        if (!strcmp(pe_table_text(t, r, c), label)) return true;
    return false;
}

static bool add_source_rows(PeTable *t, const Source *s, const int *files, const int *lines, int file) {
    if (!reserve_rows(t, t->nrow + s->nrow)) return false;
    int from[PE_MAX_COLUMNS + 1];
    for (int c = 0; c < t->ncol; c++) from[c] = source_column(s, t->names[c]);
    for (int r = 0; r < s->nrow; r++) {
        const int row = t->nrow + r;
        for (int c = 0; c < t->ncol; c++) {
            PeCell cell = {PE_CELL_TEXT, 0, 0};
            const char *text = s->label;
            if (from[c] >= 0) {
                cell = s->cells[r * s->ncol + from[c]];
                text = s->pool + cell.text;
            }
            cell.text = intern(t, text);
            if (cell.text < 0) return false;
            t->cells[row * t->ncol + c] = cell;
        }
        t->row_file[row] = files ? files[r] : file;
        t->row_line[row] = lines[r];
    }
    t->nrow += s->nrow;
    return true;
}

bool pe_table_import(PeTable *dst, const PeRawTable *files, const char *const *file_names, int nfiles,
                     const PeImportOptions *o, PeDiags *d) {
    if (nfiles < 1) return false;
    const bool keep = o->append && dst->ncol > 0;
    const int base = keep ? 1 : 0, nsource = nfiles + base, old_files = keep ? dst->nfile : 0;
    const int before = d->total;
    PeTable t = {0};
    Source *src = calloc((size_t)nsource, sizeof *src);
    char(*labels)[PE_NAME_CAP] = calloc((size_t)nsource, sizeof *labels);
    if (!src || !labels) goto no_memory;

    if (keep) {
        src[0] = (Source){dst->ncol, dst->nrow, dst->names, dst->cells, dst->pool, labels[0]};
        run_label(dst->nfile ? dst->files[0] : "typed", labels[0]);
    }
    long rows = keep ? dst->nrow : 0;
    bool any_run = false;
    for (int i = 0; i < nfiles; i++) {
        const PeRawTable *f = &files[i];
        src[i + base] = (Source){f->ncol, f->nrow, f->names, f->cells, f->pool, labels[i + base]};
        rows += f->nrow;
        char label[PE_NAME_CAP];
        run_label(file_names[i], label);
        const size_t n = strlen(label);
        for (int k = 2; label_taken(keep ? dst : &t, labels, i + base, label); k++) snprintf(label + n, 8, "_%d", k % 100000);
        strcpy(labels[i + base], label);
    }
    for (int i = 0; i < nsource; i++) {
        any_run = any_run || source_column(&src[i], "run") >= 0;
        if (i == 0 || same_columns(&src[0], &src[i])) continue;
        char have[90], want[90];
        list_columns(&src[i], have, sizeof have);
        list_columns(&src[0], want, sizeof want);
        pe_diag_add(d, 0, 0, 0, "%.40s has columns %s, but %s has %s. Files loaded together need the same columns.",
                    file_names[i - base], have, keep ? "the table" : "the first file", want);
        pe_diag_help(d, "several-files");
    }
    if (rows > PE_MAX_ROWS) {
        pe_diag_add(d, 0, 0, 0, "Together these have %ld rows. The limit is %d.", rows, PE_MAX_ROWS);
        pe_diag_help(d, "limits");
    }
    if (d->total != before) goto refused;

    /* Columns keep the first source's order; a run column goes in front when one is needed. */
    const bool add_run = source_column(&src[0], "run") < 0 && (any_run || nsource > 1);
    t.ncol = src[0].ncol + (add_run ? 1 : 0);
    if (t.ncol > PE_MAX_COLUMNS) {
        pe_diag_add(d, 0, 0, 0, "There are more than %d columns.", PE_MAX_COLUMNS);
        pe_diag_help(d, "limits");
        goto refused;
    }
    if (o->check_only) {
        free(src);
        free(labels);
        return true;
    }
    t.names = calloc((size_t)t.ncol, sizeof *t.names);
    t.nfile = old_files + nfiles;
    t.files = calloc((size_t)t.nfile, sizeof *t.files);
    if (!t.names || !t.files) goto no_memory;
    if (add_run) strcpy(t.names[0], "run");
    memcpy(t.names + (add_run ? 1 : 0), src[0].names, (size_t)src[0].ncol * sizeof *t.names);
    if (old_files) memcpy(t.files, dst->files, (size_t)old_files * sizeof *t.files);
    for (int i = 0; i < nfiles; i++) snprintf(t.files[old_files + i], sizeof t.files[0], "%s", file_names[i]);

    if (keep && !add_source_rows(&t, &src[0], dst->row_file, dst->row_line, 0)) goto no_memory;
    for (int i = 0; i < nfiles; i++)
        if (!add_source_rows(&t, &src[i + base], NULL, files[i].row_line, old_files + i)) goto no_memory;

    free(src);
    free(labels);
    pe_table_free(dst);
    *dst = t;
    return true;

no_memory:
    pe_diag_add(d, 0, 0, 0, "There is not enough memory for this data.");
    pe_diag_help(d, "limits");
refused:
    free(src);
    free(labels);
    pe_table_free(&t);
    return false;
}
