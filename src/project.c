#include "project.h"
#include "text.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Parts start with a line such as [model]. Inside them a line that starts with [ or \ has one more \
 * in front, so no text of the user can be taken for the start of a part. */
typedef enum { MODEL, DATA, PARAMETERS, SETTINGS, RESULTS, END, PARTS } Part;
static const char *const PART[PARTS] = {"[model]", "[data]", "[parameters]", "[settings]", "[results]", "[end]"};
static const char MAGIC[] = "Theta-hat project ", PARAMETER_ROW[] = "name,start,lower,upper",
                  RESULT_ROW[] = "name,run,estimate,standard_error";
static const char *const DRAWS[] = {"auto", "rows", "runs"}; /* by PeBootMethod; residuals are the automatic choice */
static const f64 LEVELS[] = {0.8, 0.9, 0.95, 0.99};
static const int REFITS[] = {500, 2000, 10000};
enum { MOST_ROWS = 4096 }; /* parameters or estimates */

bool pe_project_name(const char *file) {
    static const char end[] = ".theta";
    const size_t n = strlen(file), k = sizeof end - 1;
    if (n < k) return false;
    for (size_t i = 0; i < k; i++) {
        const char c = file[n - k + i];
        if ((c >= 'A' && c <= 'Z' ? c + 32 : c) != end[i]) return false;
    }
    return true;
}

void pe_project_free(PeProject *p) {
    free(p->text);
    free(p->rows);
    free(p->saved);
    pe_table_free(&p->table);
    memset(p, 0, sizeof *p);
}

bool pe_project_open(PeProject *p, PeSession *s) {
    if (!pe_session_replace(s, p->text, &p->table, p->rows, p->nrow, p->saved, p->nsaved)) return false;
    pe_session_set_level(s, p->level);
    pe_session_set_boot_options(s, &p->boot);
    pe_project_free(p);
    return true;
}

/* ---- reading ------------------------------------------------------------------ */

typedef struct {
    const char *file;
    PeDiags *d;
} Reader;

/* Adds "a.theta line 3" and the rest; without a line only "a.theta". Always false. */
#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static bool bad(const Reader *r, int line, const char *fmt, ...) {
    char rest[200], where[24] = "";
    va_list args;
    va_start(args, fmt);
    vsnprintf(rest, sizeof rest, fmt, args);
    va_end(args);
    if (line) snprintf(where, sizeof where, " line %d", line);
    pe_diag_add(r->d, line, 0, 0, "%.60s%s%s", r->file, where, rest);
    pe_diag_help(r->d, "project-files");
    return false;
}
static bool no_memory(const Reader *r) { return bad(r, 0, " needs more memory than there is."); }

/* The text of a part, cut into fields in place. */
typedef struct {
    char *at;
    int line; /* in the file */
    int count, start_line; /* of the record just read */
    char *field[PE_MAX_COLUMNS];
} Rows;

static char *trimmed(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    return s;
}

/* The next record that is not a blank line. False at the end, or with *ok false after a message. */
static bool next_row(const Reader *r, Rows *c, bool *ok) {
    for (;;) {
        const size_t n = strspn(c->at, " \t");
        if (c->at[n] != '\n') break;
        c->at += n + 1;
        c->line++;
    }
    if (!c->at[strspn(c->at, " \t")]) return false;
    c->count = 0;
    c->start_line = c->line;
    for (bool more = true; more;) {
        if (c->count == PE_MAX_COLUMNS) return *ok = bad(r, c->start_line, " has more than %d values.", PE_MAX_COLUMNS);
        char *s = c->at + strspn(c->at, " \t"), *end;
        if (*s == '"') {
            char *out = ++s;
            const int from = c->line;
            for (end = s; *end && (*end != '"' || end[1] == '"'); end++) {
                if (*end == '"') end++;
                if (*end == '\n') c->line++;
                *out++ = *end;
            }
            if (!*end) return *ok = bad(r, from, ": the quote (\") opened here is never closed.");
            end++;
            end += strspn(end, " \t");
            if (*end && *end != ',' && *end != '\n') return *ok = bad(r, c->line, " has text after the closing quote (\").");
            c->at = end + (*end != 0);
            more = *end == ',';
            c->line += *end == '\n';
            *out = 0;
        } else {
            end = s + strcspn(s, ",\n");
            c->at = end + (*end != 0);
            more = *end == ',';
            c->line += *end == '\n';
            *end = 0;
        }
        c->field[c->count++] = trimmed(s);
    }
    return true;
}

/* A table whose header must be exactly this one. */
static bool begin_rows(const Reader *r, Rows *c, const char *header, int columns, bool *any) {
    bool ok = true;
    *any = next_row(r, c, &ok);
    if (!*any) return ok;
    const char *h = header;
    for (int i = 0; i < c->count; i++) {
        const size_t n = strlen(c->field[i]);
        if (i >= columns || strncmp(h, c->field[i], n) != 0 || h[n] != (i + 1 < columns ? ',' : 0)) ok = false;
        if (!ok) break;
        h += n + 1;
    }
    return ok && c->count == columns ? true : bad(r, c->start_line, ": the column names here must be %s.", header);
}

static bool same_width(const Reader *r, const Rows *c, int columns) {
    if (c->count == columns) return true;
    return bad(r, c->start_line, " has %d value%s, but there %s %d column%s.", c->count, c->count == 1 ? "" : "s",
               columns == 1 ? "is" : "are", columns, columns == 1 ? "" : "s");
}

/* An empty field means blank. */
static bool number(const Reader *r, const Rows *c, const char *text, f64 blank, f64 *out) {
    *out = blank;
    if (!*text) return true;
    return pe_parse_number(text, strlen(text), false, out) || bad(r, c->start_line, ": \"%.40s\" is not a number.", text);
}

static bool read_data(const Reader *r, Rows *c, PeTable *t) {
    bool ok = true;
    if (!next_row(r, c, &ok)) return ok;
    const int columns = c->count;
    for (int i = 0; i < columns; i++) {
        const char *name = c->field[i];
        if (!pe_name_valid(name) && strcmp(name, "run") != 0)
            return bad(r, c->start_line, ": \"%.60s\" cannot be a column name. Use letters, digits and underscores, starting with a letter.", name);
        if (pe_table_column(t, name) >= 0) return bad(r, c->start_line, ": two columns are named %s.", name);
        if (!pe_table_add_column(t, name)) return no_memory(r);
    }
    while (next_row(r, c, &ok)) {
        if (!same_width(r, c, columns)) return false;
        if (t->nrow == PE_MAX_ROWS) return bad(r, c->start_line, ": there are more than %d rows.", PE_MAX_ROWS);
        const int row = pe_table_add_row(t);
        if (row < 0) return no_memory(r);
        for (int i = 0; i < columns; i++)
            if (!pe_table_set_cell(t, row, i, c->field[i])) return no_memory(r);
    }
    return ok;
}

/* Room for one more in a list that grows by doubling. */
static void *room(void *list, int n, size_t size) {
    if (n && (n & (n - 1))) return list;
    return realloc(list, (size_t)(n ? 2 * n : 1) * size);
}

static bool good_name(const Reader *r, const Rows *c, const char *name) {
    return pe_name_valid(name) || bad(r, c->start_line, ": \"%.60s\" cannot be a parameter name.", name);
}

static bool read_parameters(const Reader *r, Rows *c, PeProject *p) {
    bool any, ok = begin_rows(r, c, PARAMETER_ROW, 4, &any);
    if (!ok || !any) return ok;
    while (next_row(r, c, &ok)) {
        const char *name = c->field[0];
        PeParamRow row = {0};
        if (!same_width(r, c, 4) || !good_name(r, c, name)) return false;
        if (!number(r, c, c->field[1], NAN, &row.start) || !number(r, c, c->field[2], -INFINITY, &row.lo) ||
            !number(r, c, c->field[3], INFINITY, &row.hi))
            return false;
        for (int i = 0; i < p->nrow; i++)
            if (!strcmp(p->rows[i].name, name)) return bad(r, c->start_line, ": %s is listed twice.", name);
        if (p->nrow == MOST_ROWS) return bad(r, c->start_line, ": there are more than %d parameters.", MOST_ROWS);
        PeParamRow *rows = room(p->rows, p->nrow, sizeof *rows);
        if (!rows) return no_memory(r);
        p->rows = rows;
        strcpy(row.name, name);
        rows[p->nrow++] = row;
    }
    return ok;
}

static bool read_results(const Reader *r, Rows *c, PeProject *p) {
    bool any, ok = begin_rows(r, c, RESULT_ROW, 4, &any);
    if (!ok || !any) return ok;
    while (next_row(r, c, &ok)) {
        PeSavedEstimate e = {0};
        if (!same_width(r, c, 4) || !good_name(r, c, c->field[0])) return false;
        for (int i = 2; i < 4; i++)
            if (!pe_parse_number(c->field[i], strlen(c->field[i]), false, i == 2 ? &e.value : &e.se))
                return bad(r, c->start_line, ": \"%.40s\" is not a number.", c->field[i]);
        if (p->nsaved == MOST_ROWS) return bad(r, c->start_line, ": there are more than %d estimates.", MOST_ROWS);
        PeSavedEstimate *saved = room(p->saved, p->nsaved, sizeof *saved);
        if (!saved) return no_memory(r);
        p->saved = saved;
        strcpy(e.name, c->field[0]);
        snprintf(e.run, sizeof e.run, "%s", c->field[1]);
        saved[p->nsaved++] = e;
    }
    return ok;
}

static bool read_setting(const Reader *r, int line, const char *key, const char *value, PeProject *p) {
    f64 v = NAN;
    const bool numeric = pe_parse_number(value, strlen(value), false, &v);
    if (!strcmp(key, "level")) {
        for (int i = 0; numeric && i < ARRAY_LEN(LEVELS); i++)
            if (v == LEVELS[i]) return p->level = v, true;
        return bad(r, line, ": the level must be 0.8, 0.9, 0.95 or 0.99.");
    }
    if (!strcmp(key, "bootstrap")) {
        for (int i = 0; i < ARRAY_LEN(DRAWS); i++)
            if (!strcmp(value, DRAWS[i])) return p->boot.method = (PeBootMethod)i, true;
        return bad(r, line, ": the bootstrap must be auto, rows or runs.");
    }
    if (!strcmp(key, "refits")) {
        for (int i = 0; numeric && i < ARRAY_LEN(REFITS); i++)
            if (v == REFITS[i]) return p->boot.refits = REFITS[i], true;
        return bad(r, line, ": the refits must be 500, 2000 or 10000.");
    }
    if (!strcmp(key, "seed")) {
        if (numeric && v >= 0 && v <= 2147483647 && v == floor(v)) return p->boot.seed = (u64)v, true;
        return bad(r, line, ": the seed must be a whole number from 0 to 2147483647.");
    }
    return bad(r, line, ": \"%.40s\" is not a setting.", key);
}

static bool read_settings(const Reader *r, char *text, int line, PeProject *p) {
    for (; *text; line++) {
        char *end = text + strcspn(text, "\n"), *next = end + (*end != 0);
        *end = 0;
        char *equals = strchr(text, '='), *key = trimmed(text);
        if (*key) {
            if (!equals) return bad(r, line, " must be a setting, such as level = 0.95.");
            *equals = 0;
            if (!read_setting(r, line, trimmed(key), trimmed(equals + 1), p)) return false;
        }
        text = next;
    }
    return true;
}

static bool read_part(const Reader *r, Part part, char *text, int line, PeProject *p) {
    Rows *c = NULL;
    bool ok = false;
    if (part == MODEL) {
        if (strlen(text) > PE_MAX_SOURCE) return bad(r, line, ": the model is longer than %d characters.", PE_MAX_SOURCE);
        p->text = malloc(strlen(text) + 1);
        if (!p->text) return no_memory(r);
        strcpy(p->text, text);
        return true;
    }
    if (part == SETTINGS) return read_settings(r, text, line, p);
    c = calloc(1, sizeof *c);
    if (!c) return no_memory(r);
    c->at = text;
    c->line = line;
    if (part == DATA) ok = read_data(r, c, &p->table);
    if (part == PARAMETERS) ok = read_parameters(r, c, p);
    if (part == RESULTS) ok = read_results(r, c, p);
    free(c);
    return ok;
}

/* Take the text of a part apart from the file: without the line end and the empty line that close it,
 * and without the \ in front of some lines. It never grows, so this works in place. */
static void unwrap(char *from, char *to) {
    if (to > from) to--;
    if (to > from && to[-1] == '\n') to--;
    *to = 0;
    char *out = from;
    for (const char *s = from; *s;) {
        if (*s == '\\') s++;
        while (*s && *s != '\n') *out++ = *s++;
        if (*s) *out++ = *s++;
    }
    *out = 0;
}

static bool read_parts(const Reader *r, char *s, PeProject *p) {
    bool seen[PARTS] = {0};
    Part part = PARTS; /* none yet */
    char *begin = s;
    int begin_line = 0;
    for (int line = 1; *s; line++) {
        char *end = s + strcspn(s, "\n"), *next = end + (*end != 0);
        if (part == END) {
            if (s[strspn(s, " \t\n")]) return bad(r, line, ": there is text after [end].");
            return true;
        }
        if (*s == '[') {
            char name[40];
            size_t n = (size_t)(end - s);
            while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
            snprintf(name, sizeof name, "%.*s", (int)MIN(n, sizeof name - 1), s);
            int k = 0;
            while (k < PARTS && strcmp(PART[k], name) != 0) k++;
            if (k == PARTS) return bad(r, line, ": %s is not a part of a project.", name);
            if (seen[k]) return bad(r, line, ": there is a second %s.", name);
            seen[k] = true;
            if (part != PARTS) {
                unwrap(begin, s);
                if (!read_part(r, part, begin, begin_line, p)) return false;
            }
            part = (Part)k;
            begin = next;
            begin_line = line + 1;
        } else if (part == PARTS && line > 1 && *s != '#' && s + strspn(s, " \t") != end) {
            return bad(r, line, " belongs to no part. Parts start with a line such as [model].");
        }
        s = next;
    }
    return part == END || bad(r, 0, " is incomplete: its last line, [end], is missing. It may have been cut off while it was saved or copied.");
}

bool pe_project_read(PeProject *p, const char *file, const void *bytes, size_t len, PeDiags *d) {
    const Reader r = {file, d};
    *p = (PeProject){.level = 0.95, .boot = {PE_BOOT_RESIDUAL, PE_BOOT_DEFAULT, 1}};
    char *text = NULL;
    size_t n = 0;
    bool ok = false;
    const u8 *s = bytes;
    if (len > PE_MAX_FILE) bad(&r, 0, " is larger than 8 MB.");
    else if (!s) bad(&r, 0, " could not be read.");
    else {
        if (len >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3)) s += 3, len -= 3;
        const size_t k = sizeof MAGIC - 1;
        long format = 0;
        if (len > k && !memcmp(s, MAGIC, k) && !memchr(s, 0, len)) {
            text = pe_clean_text(s, len, &n);
            if (text) {
                text[n] = 0;
                char *end;
                format = strtol(text + k, &end, 10);
                if (end[strspn(end, " \t")] != '\n') format = 0;
            } else {
                no_memory(&r);
            }
        }
        if (text && format > PE_PROJECT_FORMAT) bad(&r, 0, " was saved by a newer version of Theta-hat. Open it with that version.");
        else if (text && format == PE_PROJECT_FORMAT) ok = read_parts(&r, text, p);
        else if (!d->total) bad(&r, 0, " is not a Theta-hat project. To load data, use a CSV file.");
    }
    free(text);
    if (ok && !p->text) {
        p->text = calloc(1, 1);
        ok = p->text || no_memory(&r);
    }
    if (!ok) pe_project_free(p);
    return ok;
}

/* ---- writing ------------------------------------------------------------------ */

/* The shortest text that gives exactly this number again. */
static void put_number(PeText *t, const char *before, f64 v) {
    char s[40];
    f64 back;
    for (int digits = 15; digits <= 17; digits++) {
        snprintf(s, sizeof s, "%.*g", digits, v);
        if (pe_parse_number(s, strlen(s), false, &back) && back == v) break;
    }
    pe_text_put(t, "%s%s", before, s);
}

static void put_field(PeText *t, const char *s) {
    if (!s[strcspn(s, ",\"\n")]) {
        pe_text_put(t, "%s", s);
        return;
    }
    pe_text_put(t, "\"");
    while (*s) {
        const int n = (int)strcspn(s, "\"");
        pe_text_put(t, "%.*s%s", n, s, s[n] ? "\"\"" : "");
        s += n + (s[n] != 0);
    }
    pe_text_put(t, "\"");
}

static void put_table(PeText *t, const PeTable *d) {
    for (int c = 0; c < d->ncol; c++) pe_text_put(t, "%s%s", c ? "," : "", d->names[c]);
    for (int r = 0; r < d->nrow; r++) {
        pe_text_put(t, "\n");
        for (int c = 0; c < d->ncol; c++) {
            const PeCell *cell = pe_table_cell(d, r, c);
            const char *s = pe_table_text(d, r, c);
            f64 v = 0;
            if (c) pe_text_put(t, ",");
            /* The cell may come from a file with decimal commas, which this one does not have. */
            if (pe_cell_parse(s, false, &v) == cell->kind && (cell->kind == PE_CELL_TEXT || cell->kind == PE_CELL_BLANK || v == cell->num)) {
                if (*s || d->ncol > 1) put_field(t, s);
                else pe_text_put(t, "\"\""); /* not a blank line, which would be skipped */
            } else if (cell->kind == PE_CELL_TEXT) {
                pe_text_put(t, "'%s", s); /* it was no number there and must not become one */
            } else {
                put_number(t, cell->kind == PE_CELL_BELOW ? "<" : cell->kind == PE_CELL_ABOVE ? ">" : "", cell->num);
            }
        }
    }
}

static void put_parameter(PeText *t, const PeParamRow *r) {
    if (isnan(r->start) && !isfinite(r->lo) && !isfinite(r->hi)) return;
    pe_text_put(t, "\n%s,", r->name);
    if (isfinite(r->start)) put_number(t, "", r->start);
    pe_text_put(t, ",");
    if (isfinite(r->lo)) put_number(t, "", r->lo);
    pe_text_put(t, ",");
    if (isfinite(r->hi)) put_number(t, "", r->hi);
}

static void put_parameters(PeText *t, const PeSession *s, bool valid) {
    pe_text_put(t, "%s", PARAMETER_ROW);
    const PeParamRow *r, *shown;
    const int n = pe_session_nparam(s);
    for (int i = 0; i < n; i++) put_parameter(t, pe_session_param((PeSession *)s, i));
    /* While the model has an error, nobody can tell which other names it will need again. */
    for (int i = 0; !valid && (r = pe_session_remembered(s, i)) != NULL; i++) {
        int k = 0;
        while (k < n && (shown = pe_session_param((PeSession *)s, k), strcmp(shown->name, r->name) != 0)) k++;
        if (k == n) put_parameter(t, r);
    }
}

static bool put_results(PeText *t, const PeView *v) {
    const bool sound = v->params && v->stats && v->stats->intervals_ok;
    if (!sound && (v->params || !v->nsaved)) return false;
    pe_text_put(t, "%s", RESULT_ROW);
    const PeProblem p = {v->model, v->tape, v->data};
    const int n = sound ? pe_problem_nfree(&p) : v->nsaved;
    for (int i = 0; i < n; i++) {
        int run = -1;
        const char *name = sound ? v->model->sym[v->model->param_sym[pe_problem_slot(&p, i, &run)]].name : v->saved[i].name;
        pe_text_put(t, "\n%s,", name);
        put_field(t, !sound ? v->saved[i].run : run >= 0 ? v->data->run_names[run] : "");
        put_number(t, ",", sound ? v->params[i] : v->saved[i].value);
        put_number(t, ",", sound ? v->stats->se[i] : v->saved[i].se);
    }
    return true;
}

static void put_part(PeText *t, Part part, PeText *content) {
    const char *s = content->s ? content->s : "";
    pe_text_put(t, "%s\n", PART[part]);
    for (;;) {
        const int n = (int)strcspn(s, "\n");
        pe_text_put(t, "%s%.*s\n", *s == '[' || *s == '\\' ? "\\" : "", n, s);
        if (!s[n]) break;
        s += n + 1;
    }
    pe_text_put(t, "\n");
    t->failed = t->failed || content->failed;
    free(content->s);
}

char *pe_project_write(const PeSession *s, PeDiags *d) {
    PeView v;
    pe_session_view(s, &v);
    PeText t = {0}, model = {0}, data = {0}, parameters = {0}, settings = {0}, results = {0};
    pe_text_put(&t, "%s%d\n# The model, data and settings of Theta-hat, as text. Fits are worked out again after opening.\n\n", MAGIC, PE_PROJECT_FORMAT);
    pe_text_put(&model, "%s", pe_session_text(s));
    put_part(&t, MODEL, &model);
    put_table(&data, v.table);
    put_part(&t, DATA, &data);
    put_parameters(&parameters, s, v.model != NULL);
    put_part(&t, PARAMETERS, &parameters);
    put_number(&settings, "level = ", v.level);
    pe_text_put(&settings, "\nbootstrap = %s\nrefits = %d\nseed = %llu", DRAWS[v.boot_options.method], v.boot_options.refits,
                (unsigned long long)v.boot_options.seed);
    put_part(&t, SETTINGS, &settings);
    if (put_results(&results, &v)) put_part(&t, RESULTS, &results);
    pe_text_put(&t, "%s\n", PART[END]);
    char *text = pe_text_finish(&t);
    if (text && strlen(text) <= PE_MAX_FILE) return text;
    if (text) pe_diag_add(d, 0, 0, 0, "This project would be larger than 8 MB, too large to open again. Remove columns or rows that the model does not use.");
    else pe_diag_add(d, 0, 0, 0, "There is not enough memory to save this project.");
    pe_diag_help(d, "project-files");
    free(text);
    return NULL;
}
