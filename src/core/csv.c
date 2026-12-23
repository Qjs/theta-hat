#include "core/csv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int text; /* offset in pool */
    bool blank;
} Field;

typedef struct {
    int first, count, used; /* used: up to the last field that is not blank */
    int line;
} Record;

typedef struct {
    char *pool;
    int npool;
    Field *fields;
    int nfield, cap_field;
    Record *records;
    int nrecord, cap_record;
    int empty_records;  /* only separators */
    int unclosed_line;  /* 0 when every quote is closed */
    int stray_line;     /* the first with text after a closing quote, or 0 */
    bool too_wide, no_memory;
} Records;

enum { RAW_WIDTH = 4096 };

static void records_free(Records *r) {
    free(r->pool);
    free(r->fields);
    free(r->records);
    memset(r, 0, sizeof *r);
}

static bool add_field(Records *r, int text) {
    if (r->nfield == r->cap_field) {
        int cap = r->cap_field ? r->cap_field * 2 : 256;
        Field *f = realloc(r->fields, (size_t)cap * sizeof *f);
        if (!f) return !(r->no_memory = true);
        r->fields = f;
        r->cap_field = cap;
    }
    /* Trim spaces around the text. */
    char *s = r->pool + text, *e = s + strlen(s);
    while (*s == ' ' || *s == '\t') s++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
    r->fields[r->nfield++] = (Field){(int)(s - r->pool), !*s};
    return true;
}

/* Close the record that started at field `first`. */
static bool end_record(Records *r, int first, int line) {
    Record rec = {first, r->nfield - first, 0, line};
    for (int i = 0; i < rec.count; i++)
        if (!r->fields[first + i].blank) rec.used = i + 1;
    if (!rec.used) {
        if (rec.count > 1) r->empty_records++;
        r->nfield = first;
        return true;
    }
    if (r->nrecord == r->cap_record) {
        int cap = r->cap_record ? r->cap_record * 2 : 256;
        Record *n = realloc(r->records, (size_t)cap * sizeof *n);
        if (!n) return !(r->no_memory = true);
        r->records = n;
        r->cap_record = cap;
    }
    r->records[r->nrecord++] = rec;
    return true;
}

/* Split text (with \n line ends) into at most max_records records. */
static void split(const char *s, size_t len, char delim, int max_records, Records *r) {
    memset(r, 0, sizeof *r);
    r->pool = malloc(len * 2 + 2); /* a terminator per field, plus the last one */
    if (!r->pool) {
        r->no_memory = true;
        return;
    }
    size_t i = 0;
    int line = 1;
    while (i < len && r->nrecord < max_records) {
        const int first = r->nfield, start_line = line;
        for (;;) {
            const int text = r->npool;
            size_t j = i;
            while (j < len && s[j] == ' ') j++;
            if (j < len && s[j] == '"') {
                const int quote_line = line;
                i = j + 1;
                for (;;) {
                    if (i >= len) {
                        r->unclosed_line = quote_line;
                        return;
                    }
                    if (s[i] == '"') {
                        if (i + 1 < len && s[i + 1] == '"') i++;
                        else break;
                    }
                    if (s[i] == '\n') line++;
                    r->pool[r->npool++] = s[i++];
                }
                i++;
                while (i < len && (s[i] == ' ' || s[i] == '\t') && s[i] != delim) i++;
                if (i < len && s[i] != delim && s[i] != '\n' && !r->stray_line) r->stray_line = line;
            }
            while (i < len && s[i] != delim && s[i] != '\n') r->pool[r->npool++] = s[i++];
            r->pool[r->npool++] = 0;
            if (r->nfield - first == RAW_WIDTH) {
                r->too_wide = true;
                return;
            }
            if (!add_field(r, text)) return;
            if (i < len && s[i] == delim) {
                i++;
                continue;
            }
            if (i < len) {
                i++;
                line++;
            }
            break;
        }
        if (!end_record(r, first, start_line)) return;
    }
}

static char detect_delim(const char *s, size_t len) {
    static const char choices[] = {',', '\t', ';'};
    char best = ',';
    int best_score = 0;
    for (int c = 0; c < 3; c++) {
        Records r;
        split(s, len, choices[c], 20, &r);
        int score = 0;
        if (r.nrecord && r.records[0].count > 1 && !r.stray_line)
            for (int i = 0; i < r.nrecord; i++) score += r.records[i].count == r.records[0].count;
        if (score > best_score) {
            best_score = score;
            best = choices[c];
        }
        records_free(&r);
    }
    return best;
}

/* Length of a valid UTF-8 sequence at s, or 0. */
static size_t utf8_length(const unsigned char *s, size_t left) {
    size_t n = s[0] < 0x80 ? 1 : s[0] >= 0xC2 && s[0] < 0xE0 ? 2 : s[0] >= 0xE0 && s[0] < 0xF0 ? 3 : s[0] >= 0xF0 && s[0] < 0xF5 ? 4 : 0;
    if (!n || n > left) return 0;
    for (size_t i = 1; i < n; i++)
        if ((s[i] & 0xC0) != 0x80) return 0;
    if ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] > 0x9F) || (s[0] == 0xF0 && s[1] < 0x90) ||
        (s[0] == 0xF4 && s[1] > 0x8F))
        return 0;
    return n;
}

/* Copy with \n line ends and "?" for bytes that are not UTF-8. */
static char *clean_text(const unsigned char *s, size_t len, size_t *out_len) {
    char *t = malloc(len + 1);
    if (!t) return NULL;
    size_t n = 0;
    for (size_t i = 0; i < len;) {
        if (s[i] == '\r') {
            t[n++] = '\n';
            i += i + 1 < len && s[i + 1] == '\n' ? 2 : 1;
            continue;
        }
        const size_t k = utf8_length(s + i, len - i);
        if (!k) {
            t[n++] = '?';
            i++;
            continue;
        }
        memcpy(t + n, s + i, k);
        n += k;
        i += k;
    }
    *out_len = n;
    return t;
}

PeCellKind pe_cell_parse(const char *text, bool decimal_comma, double *num) {
    while (*text == ' ' || *text == '\t') text++;
    const size_t n = strlen(text);
    if (!n) return PE_CELL_BLANK;
    if (pe_parse_number(text, n, decimal_comma, num)) return PE_CELL_NUM;
    if ((*text == '<' || *text == '>') && pe_parse_number(text + 1, n - 1, decimal_comma, num))
        return *text == '<' ? PE_CELL_BELOW : PE_CELL_ABOVE;
    return PE_CELL_TEXT;
}

static bool word_char(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

void pe_name_adjust(const char *label, const char *fallback, char out[PE_NAME_CAP]) {
    char lower[4] = "";
    if (strlen(label) == 3)
        for (int i = 0; i < 3; i++) lower[i] = (char)(label[i] >= 'A' && label[i] <= 'Z' ? label[i] + 32 : label[i]);
    if (!strcmp(lower, "run") || pe_name_valid(label)) {
        strcpy(out, *lower && !strcmp(lower, "run") ? "run" : label);
        return;
    }
    /* Leave room for a prefix, an underscore and a number. */
    size_t n = 0;
    const size_t cap = PE_NAME_CAP - 10;
    bool gap = false;
    for (const char *s = label; *s && n < cap; s++) {
        if (!word_char(*s)) {
            gap = n > 0;
            continue;
        }
        if (n == 0 && *s >= '0' && *s <= '9') {
            memcpy(out, "c_", 2);
            n = 2;
        }
        if (gap) out[n++] = '_';
        gap = false;
        out[n++] = *s;
    }
    out[n] = 0;
    if (!n) strcpy(out, fallback);
    if (pe_word_reserved(out)) strcat(out, "_");
}

static void name_columns(PeRawTable *t) {
    for (int c = 0; c < t->ncol; c++) {
        char fallback[24];
        snprintf(fallback, sizeof fallback, "col%d", c + 1);
        pe_name_adjust(t->original_names[c], fallback, t->names[c]);
        const size_t base = strlen(t->names[c]);
        for (int k = 2;; k++) {
            int same = 0;
            while (same < c && strcmp(t->names[same], t->names[c]) != 0) same++;
            if (same == c) break;
            snprintf(t->names[c] + (base < PE_NAME_CAP - 8 ? base : PE_NAME_CAP - 8), 8, "_%d", k % 1000);
        }
    }
}

#define FAIL(HELP, LINE, ...)                        \
    do {                                             \
        pe_diag_add(d, LINE, 0, 0, __VA_ARGS__);     \
        pe_diag_help(d, HELP);                       \
    } while (0)

/* Checks that need no parsing. Returns false after adding a message. */
static bool plausible_text(const unsigned char *s, size_t len, const char *file, PeDiags *d) {
    if (len > PE_MAX_FILE) {
        FAIL("limits", 0, "%s is larger than 8 MB. Split it into smaller files.", file);
        return false;
    }
    if (len >= 4 && (!memcmp(s, "PK\3\4", 4) || !memcmp(s, "\xD0\xCF\x11\xE0", 4))) {
        FAIL("spreadsheets", 0, "%s is a spreadsheet file. In your spreadsheet app, save or export it as CSV, then load that.", file);
        return false;
    }
    if (len >= 2 && ((s[0] == 0xFF && s[1] == 0xFE) || (s[0] == 0xFE && s[1] == 0xFF))) {
        FAIL("spreadsheets", 0, "%s uses UTF-16 text. Save it again as \"CSV UTF-8\".", file);
        return false;
    }
    if (len && memchr(s, 0, len)) {
        FAIL("spreadsheets", 0, "%s is not a text file. Load a CSV file instead.", file);
        return false;
    }
    return true;
}

static bool check_shape(const Records *r, const Field *f, bool no_header, int ncol, const char *file, PeDiags *d) {
    const int before = d->total;
    for (int i = no_header ? 0 : 1; i < r->nrecord; i++) {
        const Record *rec = &r->records[i];
        if (rec->count >= ncol && rec->used <= ncol) continue;
        const int have = rec->used > ncol ? rec->used : rec->count;
        FAIL("header-row", rec->line, "%s line %d has %d value%s, but the %s row has %d %s. Every row needs the same columns.", file,
             rec->line, have, have == 1 ? "" : "s", no_header ? "first" : "header", ncol, no_header ? "values" : "names");
    }
    for (int a = 0; a < ncol && !no_header; a++) {
        const Field *x = &f[r->records[0].first + a];
        for (int b = 0; b < a && !x->blank; b++) {
            if (strcmp(r->pool + x->text, r->pool + f[r->records[0].first + b].text) != 0) continue;
            FAIL("header-row", r->records[0].line, "%s has two columns named %.60s. Give each column its own name.", file,
                 r->pool + x->text);
            break;
        }
    }
    return d->total == before;
}

/* Cut a UTF-8 string to fit without splitting a character. */
static void copy_label(char *out, size_t cap, const char *s) {
    size_t n = strlen(s);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(out, s, n);
    out[n] = 0;
}

static bool fill(PeRawTable *t, Records *r, const PeCsvOptions *o, int ncol) {
    const bool no_header = o->first_row_is_data;
    const int skip = no_header ? 0 : 1, nrow = r->nrecord - skip;
    int keep[PE_MAX_COLUMNS], nkeep = 0;
    for (int c = 0; c < ncol; c++) {
        bool any = false;
        for (int i = 0; i < r->nrecord && !any; i++)
            any = c < r->records[i].count && !r->fields[r->records[i].first + c].blank;
        if (any) keep[nkeep++] = c;
    }
    t->ncol = nkeep;
    t->nrow = nrow;
    t->dropped_cols = r->records[0].count - nkeep;
    t->dropped_rows = r->empty_records;
    t->names = calloc((size_t)nkeep, sizeof *t->names);
    t->original_names = calloc((size_t)nkeep, sizeof *t->original_names);
    t->cells = calloc((size_t)nkeep * (size_t)nrow, sizeof *t->cells);
    t->row_line = calloc((size_t)nrow, sizeof *t->row_line);
    if (!t->names || !t->original_names || !t->cells || !t->row_line) return false;
    t->looks_headerless = true;
    for (int k = 0; k < nkeep; k++) {
        double v;
        const Field *f = &r->fields[r->records[0].first + keep[k]];
        const char *label = r->pool + f->text;
        const PeCellKind kind = pe_cell_parse(label, o->decimal_comma, &v);
        if (kind == PE_CELL_TEXT) t->looks_headerless = false;
        if (!no_header) copy_label(t->original_names[k], sizeof t->original_names[k], label);
    }
    name_columns(t);
    for (int i = 0; i < nrow; i++) {
        const Record *rec = &r->records[i + skip];
        t->row_line[i] = rec->line;
        for (int k = 0; k < nkeep; k++) {
            PeCell *cell = &t->cells[i * nkeep + k];
            const char *text = r->pool + r->fields[rec->first + keep[k]].text;
            cell->text = (int)(text - r->pool);
            cell->kind = pe_cell_parse(text, o->decimal_comma, &cell->num);
            double v;
            if (cell->kind == PE_CELL_TEXT && !o->decimal_comma && pe_cell_parse(text, true, &v) != PE_CELL_TEXT)
                t->has_decimal_commas = true;
        }
    }
    t->pool = r->pool;
    r->pool = NULL;
    return true;
}

bool pe_csv_read(const void *bytes, size_t len, const char *file, const PeCsvOptions *o, PeRawTable *out, PeDiags *d) {
    memset(out, 0, sizeof *out);
    const unsigned char *s = bytes;
    if (!plausible_text(s, len, file, d)) return false;
    if (len >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3)) s += 3, len -= 3;

    size_t n = 0;
    char *text = clean_text(s, len, &n);
    if (!text) {
        FAIL("limits", 0, "There is not enough memory to read %s.", file);
        return false;
    }
    out->delim = o->delim ? o->delim : detect_delim(text, n);
    const int skip = o->first_row_is_data ? 0 : 1;
    Records r;
    split(text, n, out->delim, PE_MAX_ROWS + skip + 1, &r);
    free(text);

    bool ok = false;
    if (r.no_memory) FAIL("limits", 0, "There is not enough memory to read %s.", file);
    else if (r.unclosed_line)
        FAIL("header-row", r.unclosed_line, "%s: the quote (\") opened on line %d is never closed.", file, r.unclosed_line);
    else if (r.stray_line)
        FAIL("numbers", r.stray_line, "%s line %d has text after the closing quote (\"). Put the whole value inside the quotes, or remove them.", file, r.stray_line);
    else if (r.too_wide || (r.nrecord && r.records[0].used > PE_MAX_COLUMNS)) FAIL("limits", 0, "%s has more than %d columns.", file, PE_MAX_COLUMNS);
    else if (!r.nrecord) FAIL("header-row", 0, "%s is empty.", file);
    else if (r.nrecord == skip) FAIL("header-row", 0, "%s has column names but no data rows.", file);
    else if (r.nrecord > PE_MAX_ROWS + skip) FAIL("limits", 0, "%s has more than %d rows.", file, PE_MAX_ROWS);
    else {
        /* Without a header, a blank last value in the first row still counts as a column. */
        int ncol = r.records[0].used;
        if (o->first_row_is_data && r.records[0].count <= PE_MAX_COLUMNS) ncol = r.records[0].count;
        ok = check_shape(&r, r.fields, o->first_row_is_data, ncol, file, d);
        if (ok && !fill(out, &r, o, ncol)) {
            FAIL("limits", 0, "There is not enough memory to read %s.", file);
            ok = false;
        }
    }
    records_free(&r);
    if (!ok) pe_raw_free(out);
    return ok;
}

void pe_raw_free(PeRawTable *t) {
    free(t->names);
    free(t->original_names);
    free(t->cells);
    free(t->row_line);
    free(t->pool);
    memset(t, 0, sizeof *t);
}
