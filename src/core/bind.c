#include "core/bind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pe_dataset_free(PeDataset *s) {
    free(s->in);
    free(s->row_run);
    free(s->run_names);
    free(s->obs_row);
    free(s->obs_eq);
    free(s->obs_y);
    free(s->obs_w);
    memset(s, 0, sizeof *s);
}

static void cell_error(PeDiags *d, const PeTable *t, int row, int col, const char *help, const char *what) {
    char where[180];
    if (t->row_file[row] >= 0)
        snprintf(where, sizeof where, "%.60s line %d", t->files[t->row_file[row]], t->row_line[row]);
    else snprintf(where, sizeof where, "Row %d", row + 1);
    pe_diag_add(d, row + 1, col + 1, 0, "%s, column %s%s", where, t->names[col], what);
    pe_diag_help(d, help);
}

/* The cell's number, or a message and false. */
static bool number_in(PeDiags *d, const PeTable *t, int row, int col, double *out) {
    const PeCell *c = pe_table_cell(t, row, col);
    if (c->kind == PE_CELL_NUM) {
        *out = c->num;
        return true;
    }
    if (c->kind == PE_CELL_BLANK) {
        cell_error(d, t, row, col, "blanks", " is blank. The model needs a value here.");
        return false;
    }
    char what[160];
    double v;
    const char *text = pe_table_text(t, row, col);
    if (c->kind == PE_CELL_TEXT && pe_parse_number(text, strlen(text), true, &v)) {
        snprintf(what, sizeof what, ": \"%.40s\" uses a decimal comma. Load the file again and turn on decimal commas, or use a point.",
                 text);
        cell_error(d, t, row, col, "decimal-commas", what);
        return false;
    }
    snprintf(what, sizeof what, ": \"%.40s\" is not a number. Correct it or leave the row out.", text);
    cell_error(d, t, row, col, "numbers", what);
    return false;
}

static int run_index(PeDataset *s, int *cap, const char *label) {
    /* Rows of one run usually sit together, so look at the latest runs first. */
    for (int i = s->nrun - 1; i >= 0; i--)
        if (!strncmp(s->run_names[i], label, PE_NAME_CAP - 1)) return i;
    if (s->nrun == *cap) {
        const int bigger = *cap ? *cap * 2 : 16;
        char(*names)[PE_NAME_CAP] = realloc(s->run_names, (size_t)bigger * sizeof *names);
        if (!names) return -1;
        s->run_names = names;
        *cap = bigger;
    }
    snprintf(s->run_names[s->nrun], PE_NAME_CAP, "%s", label);
    return s->nrun++;
}

static void no_match(const PeModel *m, const PeTable *t, PeDiags *d) {
    char cols[90] = "", eqs[60] = "";
    for (int i = 0; i < t->ncol && strlen(cols) < 60; i++)
        snprintf(cols + strlen(cols), sizeof cols - strlen(cols), "%s%.20s", i ? ", " : "", t->names[i]);
    for (int i = 0; i < m->neq && strlen(eqs) < 34; i++)
        snprintf(eqs + strlen(eqs), sizeof eqs - strlen(eqs), "%s%.20s", i ? ", " : "", m->sym[m->eq_sym[i]].name);
    pe_diag_add(d, 0, 0, 0, "No column matches an equation. Columns: %s. Equations: %s. Give one equation the name of a measured column.",
                cols, eqs);
    pe_diag_help(d, "header-row");
}

bool pe_bind(const PeModel *m, const PeTable *t, PeDataset *s, PeDiags *d) {
    memset(s, 0, sizeof *s);
    const int before = d->total;
    if (!t->nrow) {
        pe_diag_add(d, 0, 0, 0, "Load some data first.");
        pe_diag_help(d, "header-row");
        return false;
    }
    if (!m->noutput) {
        no_match(m, t, d);
        return false;
    }
    const size_t rows = (size_t)t->nrow, most = rows * (size_t)m->noutput;
    s->nrow = t->nrow;
    s->ninput = m->ninput;
    s->in = malloc((rows * (size_t)m->ninput + 1) * sizeof *s->in);
    s->row_run = malloc(rows * sizeof *s->row_run);
    s->obs_row = malloc(most * sizeof *s->obs_row);
    s->obs_eq = malloc(most * sizeof *s->obs_eq);
    s->obs_y = malloc(most * sizeof *s->obs_y);
    s->obs_w = malloc(most * sizeof *s->obs_w);
    bool memory = s->in && s->row_run && s->obs_row && s->obs_eq && s->obs_y && s->obs_w;
    const int run = pe_table_column(t, "run");
    int cap_run = 0;

    for (int r = 0; r < t->nrow && memory; r++) {
        if (run >= 0 && pe_table_cell(t, r, run)->kind == PE_CELL_BLANK) {
            cell_error(d, t, r, run, "run", " is blank. Every row needs a run name when there is a run column.");
        } else {
            s->row_run[r] = run_index(s, &cap_run, run >= 0 ? pe_table_text(t, r, run) : "all");
            memory = s->row_run[r] >= 0;
        }
        for (int i = 0; i < m->ninput; i++)
            number_in(d, t, r, m->sym[m->input_sym[i]].column, &s->in[r * m->ninput + i]);
        double w = 1;
        if (m->weight_column >= 0 && number_in(d, t, r, m->weight_column, &w) && !(w > 0))
            cell_error(d, t, r, m->weight_column, "numbers", ": a weight must be greater than 0.");
        for (int e = 0; e < m->neq; e++) {
            const PeSymbol *y = &m->sym[m->eq_sym[e]];
            if (!y->is_output) continue;
            const PeCell *c = pe_table_cell(t, r, y->column);
            if (c->kind == PE_CELL_BLANK) {
                s->skipped[e]++;
                continue;
            }
            if (c->kind == PE_CELL_BELOW || c->kind == PE_CELL_ABOVE) {
                cell_error(d, t, r, y->column, "numbers", ": values beyond a limit are not supported yet. Leave the cell blank to skip it.");
                continue;
            }
            double v;
            if (!number_in(d, t, r, y->column, &v)) continue;
            s->obs_row[s->nobs] = r;
            s->obs_eq[s->nobs] = e;
            s->obs_y[s->nobs] = v;
            s->obs_w[s->nobs++] = w;
        }
    }
    if (!memory) {
        pe_diag_add(d, 0, 0, 0, "There is not enough memory for this data.");
        pe_diag_help(d, "limits");
    } else if (!s->nobs && d->total == before) {
        pe_diag_add(d, 0, 0, 0, "There are no measured values to fit. The columns the model predicts are all blank.");
        pe_diag_help(d, "blanks");
    }
    if (d->total == before) return true;
    pe_dataset_free(s);
    return false;
}
