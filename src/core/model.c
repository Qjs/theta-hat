#include "core/model.h"
#include "core/likelihood.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const PeProgram *p;
    const char *const *cols;
    int ncols;
    PeModel *m;
    PeDiags *errors;
} Builder;

static int find_column(const Builder *b, const char *name) {
    for (int i = 0; i < b->ncols; i++)
        if (!strcmp(b->cols[i], name) && strcmp(name, "run")) return i;
    return -1;
}

/* Equal when case and underscores are ignored. */
static bool similar(const char *a, const char *b) {
    for (;;) {
        while (*a == '_') a++;
        while (*b == '_') b++;
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return false;
        if (!x) return true;
        a++;
        b++;
    }
}

static PeSymbol *symbol_of(const PeModel *m, int name) { return m->by_name[name] < 0 ? NULL : &m->sym[m->by_name[name]]; }

static PeSymbol *add_symbol(PeModel *m, int name, PeRole role, int line, int col) {
    PeSymbol *s = &m->sym[m->nsym];
    m->by_name[name] = m->nsym++;
    strcpy(s->name, m->prog->names[name]);
    s->role = role;
    s->column = s->slot = s->node = -1;
    s->line = line;
    s->col = col;
    return s;
}

static bool uses_name(const PeProgram *p, int name) {
    for (int i = 0; i < p->nst; i++) {
        if (p->st[i].kind != PE_ST_EQUATION) continue;
        for (int n = pe_subtree_first(p, p->st[i].node); n <= p->st[i].node; n++)
            if (p->nodes[n].op == PE_NAME && p->nodes[n].name == name) return true;
    }
    return false;
}

static void define_names(Builder *b) {
    const PeProgram *p = b->p;
    PeModel *m = b->m;
    int objective_line = 0;
    for (int i = 0; i < p->nst; i++) {
        const PeStatement *s = &p->st[i];
        const int len = s->len;
        if (s->kind == PE_ST_OBJECTIVE) {
            if (objective_line)
                pe_diag_add(b->errors, s->line, s->col, len, "The objective is already set on line %d. Keep only one of the two lines.", objective_line);
            else objective_line = s->line, m->objective = s->objective;
            m->by_column = s->by_column;
            if (s->weight_name >= 0) {
                m->weight_column = find_column(b, p->names[s->weight_name]);
                if (m->weight_column < 0 && b->ncols)
                    pe_diag_add(b->errors, s->line, s->col, len, "There is no data column named %s to use for weights.",
                                p->names[s->weight_name]);
            }
            continue;
        }
        const char *name = p->names[s->name];
        const PeSymbol *old = symbol_of(m, s->name);
        if (old) {
            pe_diag_add(b->errors, s->line, s->col, len, "%s is already defined on line %d.", name, old->line);
            continue;
        }
        const int column = find_column(b, name);
        if (s->kind != PE_ST_EQUATION && column >= 0) {
            pe_diag_add(b->errors, s->line, s->col, len, "%s is a data column, so it cannot also be %s. Rename one of them.",
                        name, s->kind == PE_ST_FIXED ? "fixed" : "a per-run parameter");
            continue;
        }
        if (s->kind == PE_ST_EQUATION) {
            PeSymbol *e = add_symbol(m, s->name, PE_EQUATION, s->line, s->col);
            e->node = s->node;
            e->column = column;
            e->is_output = column >= 0;
            m->neq++;
            m->noutput += e->is_output;
        } else if (s->kind == PE_ST_FIXED) {
            PeSymbol *f = add_symbol(m, s->name, PE_FIXED, s->line, s->col);
            int bad;
            if (!pe_direct_eval(p, s->node, NULL, &f->fixed, &bad))
                pe_diag_add(b->errors, s->line, s->col, len, "%s does not have a finite value.", name);
        } else {
            add_symbol(m, s->name, PE_PARAM_RUN, s->line, s->col);
            if (!uses_name(p, s->name))
                pe_diag_add(b->errors, s->line, s->col, len, "%s is not used in any equation.", name);
        }
    }
    if (!m->neq) pe_diag_add(b->errors, 0, 0, 0, "Write at least one equation, for example y = a*x + b. To fit a distribution to one column y, write y = middle.");
    if (m->neq > PE_MAX_EQUATIONS)
        pe_diag_add(b->errors, 0, 0, 0, "There are too many equations (%d at most).", PE_MAX_EQUATIONS);
}

/* Everything not defined by a statement is a data column or a parameter. */
static void classify_uses(Builder *b) {
    const PeProgram *p = b->p;
    PeModel *m = b->m;
    for (int i = 0; i < p->nst; i++) {
        if (p->st[i].kind != PE_ST_EQUATION) continue;
        for (int n = pe_subtree_first(p, p->st[i].node); n <= p->st[i].node; n++) {
            const PeNode *node = &p->nodes[n];
            if (node->op != PE_NAME) continue;
            PeSymbol *s = symbol_of(m, node->name);
            if (!s) {
                const int column = find_column(b, p->names[node->name]);
                s = add_symbol(m, node->name, column >= 0 ? PE_INPUT : PE_PARAM, node->line, node->col);
                s->column = column;
            }
            if (s->slot >= 0) continue;
            const int id = (int)(s - m->sym);
            if (s->role == PE_INPUT) {
                if (m->ninput < PE_MAX_INPUTS) m->input_sym[m->ninput] = id;
                s->slot = m->ninput++;
            } else if (s->role == PE_PARAM || s->role == PE_PARAM_RUN) {
                if (m->nparam < PE_MAX_PARAMS) m->param_sym[m->nparam] = id;
                s->slot = m->nparam++;
            }
        }
    }
    const int line = m->nsym ? m->sym[0].line : 0;
    if (m->ninput > PE_MAX_INPUTS)
        pe_diag_add(b->errors, line, 1, 0, "The model uses %d data columns as inputs. The limit is %d.", m->ninput, PE_MAX_INPUTS);
    if (m->nparam > PE_MAX_PARAMS)
        pe_diag_add(b->errors, line, 1, 0, "The model has %d parameters. The limit is %d.", m->nparam, PE_MAX_PARAMS);
}

static void report_cycle(Builder *b, const int *stack, int from, int depth) {
    const PeModel *m = b->m;
    const PeSymbol *s = &m->sym[stack[from]];
    if (from == depth - 1) {
        pe_diag_add(b->errors, s->line, s->col, (int)strlen(s->name), "circular definition: %s depends on itself.", s->name);
        return;
    }
    char path[180] = "";
    for (int i = from; i < depth && strlen(path) < 100; i++) {
        strncat(path, " -> ", sizeof path - strlen(path) - 1);
        strncat(path, m->sym[stack[(i + 1 - from) % (depth - from) + from]].name, sizeof path - strlen(path) - 1);
    }
    pe_diag_add(b->errors, s->line, s->col, (int)strlen(s->name), "circular definition: %.60s%.160s.", s->name, path);
}

/* Depth-first ordering with an explicit stack. */
static void order_equations(Builder *b) {
    const PeProgram *p = b->p;
    PeModel *m = b->m;
    int stack[PE_MAX_EQUATIONS], at[PE_MAX_EQUATIONS];
    int done = 0;
    for (int root = 0; root < m->nsym; root++) {
        if (m->sym[root].role != PE_EQUATION || m->sym[root].slot >= 0) continue;
        int depth = 1;
        stack[0] = root;
        at[0] = pe_subtree_first(p, m->sym[root].node);
        while (depth) {
            const int id = stack[depth - 1];
            PeSymbol *s = &m->sym[id];
            int child = -1;
            while (child < 0 && at[depth - 1] <= s->node) {
                const PeNode *n = &p->nodes[at[depth - 1]++];
                if (n->op != PE_NAME) continue;
                const PeSymbol *t = symbol_of(m, n->name);
                if (t && t->role == PE_EQUATION && t->slot < 0) child = m->by_name[n->name];
            }
            if (child < 0) {
                m->eq_sym[done] = id;
                s->slot = done++;
                depth--;
                continue;
            }
            for (int i = 0; i < depth; i++) {
                if (stack[i] == child) {
                    report_cycle(b, stack, i, depth);
                    return;
                }
            }
            stack[depth] = child;
            at[depth++] = pe_subtree_first(p, m->sym[child].node);
        }
    }
}

static void add_hints(const Builder *b, PeDiags *hints) {
    const PeModel *m = b->m;
    for (int i = 0; i < m->nsym; i++) {
        const PeSymbol *s = &m->sym[i];
        const bool param = s->role == PE_PARAM || s->role == PE_PARAM_RUN;
        if (!param && !(s->role == PE_EQUATION && !s->is_output)) continue;
        for (int c = 0; c < b->ncols; c++) {
            if (!similar(s->name, b->cols[c]) || !strcmp(b->cols[c], "run")) continue;
            if (param)
                pe_diag_add(hints, s->line, s->col, (int)strlen(s->name),
                            "%s is treated as a parameter. Did you mean column %s?", s->name, b->cols[c]);
            else
                pe_diag_add(hints, s->line, s->col, (int)strlen(s->name),
                            "%s does not match a data column. Did you mean column %s?", s->name, b->cols[c]);
        }
    }
}

bool pe_model_build(const PeProgram *p, const char *const *cols, int ncols, PeModel *out, PeDiags *errors, PeDiags *hints) {
    memset(out, 0, sizeof *out);
    out->prog = p;
    out->weight_column = -1;
    Builder b = {p, cols, ncols, out, errors};
    const int before = errors->total;
    const size_t n = (size_t)p->nname + 1;
    out->sym = calloc(n, sizeof *out->sym);
    out->by_name = malloc(n * sizeof *out->by_name);
    if (!out->sym || !out->by_name) {
        pe_diag_add(errors, 0, 0, 0, "Out of memory.");
        return false;
    }
    for (int i = 0; i < p->nname; i++) out->by_name[i] = -1;
    define_names(&b);
    if (errors->total == before) classify_uses(&b);
    if (errors->total == before) order_equations(&b);
    if (errors->total == before && out->objective != PE_LEAST_SQUARES && out->noutput > 1)
        pe_diag_add(errors, 0, 0, 0, "The %s objective works with one measured column so far, and this model has %d. Use least_squares.",
                    pe_objective_name(out->objective), out->noutput);
    if (errors->total == before && hints) add_hints(&b, hints);
    return errors->total == before;
}

void pe_model_free(PeModel *m) {
    free(m->sym);
    free(m->by_name);
    memset(m, 0, sizeof *m);
}

const PeSymbol *pe_model_find(const PeModel *m, const char *name) {
    for (int i = 0; i < m->nsym; i++)
        if (!strcmp(m->sym[i].name, name)) return &m->sym[i];
    return NULL;
}
