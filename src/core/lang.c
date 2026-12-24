#include "core/lang.h"
#include "q_util.h"

#include "core/number.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    const char *name;
    PeOp op;
    int nargs;
} FUNCTIONS[] = {
    {"exp", PE_EXP, 1},   {"log", PE_LOG, 1}, {"log10", PE_LOG10, 1}, {"sqrt", PE_SQRT, 1}, {"sin", PE_SIN, 1},
    {"cos", PE_COS, 1},   {"tan", PE_TAN, 1}, {"tanh", PE_TANH, 1},   {"abs", PE_ABS, 1},   {"min", PE_MIN, 2},
    {"max", PE_MAX, 2},   {"if", PE_IF, 3},
};
enum { NFUNCTIONS = ARRAY_LEN(FUNCTIONS) };

static const char PI[] = "pi";
static const char *const WORDS[] = {"fixed", "per_run", "objective", "weights", "by_column", "least_squares", "init", "loglik", "run", PI};

int pe_function_count(void) { return NFUNCTIONS; }
const char *pe_function_name(int i) { return FUNCTIONS[i].name; }

static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static bool name_char(char c) { return letter(c) || (c >= '0' && c <= '9') || c == '_'; }

bool pe_word_reserved(const char *s) {
    for (int i = 0; i < NFUNCTIONS; i++)
        if (!strcmp(s, FUNCTIONS[i].name)) return true;
    for (int i = 0; i < ARRAY_LEN(WORDS); i++)
        if (!strcmp(s, WORDS[i])) return true;
    return false;
}

bool pe_name_valid(const char *s) {
    if (!letter(s[0]) || strlen(s) >= PE_NAME_CAP) return false;
    for (const char *p = s; *p; p++)
        if (!name_char(*p)) return false;
    return !pe_word_reserved(s);
}

typedef enum { T_END, T_NUM, T_NAME, T_SYMBOL, T_BAD } TokenKind;

typedef struct {
    TokenKind kind;
    const char *s;
    int len, col;
    PeOp cmp; /* comparison symbols */
} Token;

typedef struct {
    const char *line, *end;
    int line_no, depth;
    Token t;       /* current token */
    Token before;  /* the one before it */
    bool failed;   /* this line already has a message */
    bool any_error;
    PeProgram *p;
    int cap_nodes, cap_st, cap_names;
    PeDiags *d;
} Parser;

#define FAIL(P, COL, LEN, ...)                                              \
    do {                                                                    \
        if (!(P)->failed) pe_diag_add((P)->d, (P)->line_no, COL, LEN, __VA_ARGS__); \
        (P)->failed = (P)->any_error = true;                                \
    } while (0)

static void next(Parser *P) {
    const char *s = P->t.s + P->t.len;
    P->before = P->t;
    while (s < P->end && (*s == ' ' || *s == '\t' || *s == '\r')) s++;
    Token t = {T_END, s, 0, (int)(s - P->line) + 1, PE_NUM};
    if (s == P->end || *s == '#') {
        /* Point just past the last real text, not at trailing spaces or a comment. */
        t.s = s;
        t.col = (int)(P->before.s + P->before.len - P->line) + 1;
        P->t = t;
        return;
    }
    size_t left = (size_t)(P->end - s);
    size_t n = pe_number_length(s, left, '.');
    if (n) {
        t.kind = T_NUM;
        t.len = (int)n;
    } else if (letter(*s)) {
        t.kind = T_NAME;
        while (s + t.len < P->end && name_char(s[t.len])) t.len++;
    } else if (strchr("+-*/^(),=", *s)) {
        t.kind = T_SYMBOL;
        t.len = 1;
    } else if (*s == '<' || *s == '>') {
        bool equal = left > 1 && s[1] == '=';
        t.kind = T_SYMBOL;
        t.len = equal ? 2 : 1;
        t.cmp = *s == '<' ? (equal ? PE_LE : PE_LT) : (equal ? PE_GE : PE_GT);
    } else {
        t.kind = T_BAD;
        t.len = 1;
    }
    P->t = t;
}

static bool is_symbol(const Parser *P, char c) { return P->t.kind == T_SYMBOL && P->t.len == 1 && *P->t.s == c; }
static bool is_word(const Token *t, const char *w) {
    return t->kind == T_NAME && (size_t)t->len == strlen(w) && !memcmp(t->s, w, (size_t)t->len);
}

static bool grow(void **array, int *cap, int need, size_t size) {
    if (need <= *cap) return true;
    int cap2 = *cap ? *cap * 2 : 64;
    void *bigger = realloc(*array, (size_t)cap2 * size);
    if (!bigger) return false;
    *array = bigger;
    *cap = cap2;
    return true;
}

static int add_node(Parser *P, PeOp op, int a, int b, int c, const Token *at) {
    if (P->failed) return -1;
    PeProgram *p = P->p;
    if (p->nnode == PE_MAX_NODES) {
        FAIL(P, at->col, at->len, "The model is too large (%d operations and values at most).", PE_MAX_NODES);
        return -1;
    }
    if (!grow((void **)&p->nodes, &P->cap_nodes, p->nnode + 1, sizeof *p->nodes)) {
        FAIL(P, 0, 0, "Out of memory.");
        return -1;
    }
    p->nodes[p->nnode] = (PeNode){op, a, b, c, 0, -1, P->line_no, at->col, at->len};
    return p->nnode++;
}

/* Index of the current name token, or -1 after reporting why it cannot be used. */
static int use_name(Parser *P) {
    const Token t = P->t;
    if (t.kind != T_NAME) {
        FAIL(P, t.col, t.len, "expected a name here.");
        return -1;
    }
    if (t.len >= PE_NAME_CAP) {
        FAIL(P, t.col, t.len, "This name is too long (%d characters at most).", PE_NAME_CAP - 1);
        return -1;
    }
    char name[PE_NAME_CAP];
    memcpy(name, t.s, (size_t)t.len);
    name[t.len] = 0;
    if (!strcmp(name, PI)) {
        FAIL(P, t.col, t.len, "pi is built in (3.14159...). Remove this line, or use another name.");
        return -1;
    }
    if (pe_word_reserved(name)) {
        FAIL(P, t.col, t.len, "%s is a reserved word and cannot be used as a name.", name);
        return -1;
    }
    PeProgram *p = P->p;
    for (int i = 0; i < p->nname; i++)
        if (!strcmp(p->names[i], name)) return i;
    if (!grow((void **)&p->names, &P->cap_names, p->nname + 1, sizeof *p->names)) {
        FAIL(P, 0, 0, "Out of memory.");
        return -1;
    }
    strcpy(p->names[p->nname], name);
    return p->nname++;
}

static int parse_sum(Parser *P);

static bool enter(Parser *P, const Token *at) {
    if (++P->depth <= PE_MAX_DEPTH) return true;
    FAIL(P, at->col, at->len, "This expression is nested too deeply (%d levels at most).", PE_MAX_DEPTH);
    return false;
}

static int parse_condition(Parser *P) {
    int left = parse_sum(P);
    Token op = P->t;
    if (P->failed) return -1;
    if (op.kind != T_SYMBOL || op.cmp == PE_NUM) {
        const PeNode *n = &P->p->nodes[left];
        FAIL(P, n->col, n->len, "The first part of if must be a comparison, such as x < 5.");
        return -1;
    }
    next(P);
    int right = parse_sum(P);
    return add_node(P, op.cmp, left, right, -1, &op);
}

static void close_paren(Parser *P, const Token *open) {
    if (P->failed) return;
    if (is_symbol(P, ')')) next(P);
    else if (P->t.kind == T_END) FAIL(P, open->col, 1, "unclosed ( here. Add the matching ).");
    else FAIL(P, P->t.col, P->t.len, "expected an operator or ) before \"%.*s\".", P->t.len, P->t.s);
}

static int parse_call(Parser *P, const Token *name) {
    int f = 0;
    while (f < NFUNCTIONS && !is_word(name, FUNCTIONS[f].name)) f++;
    if (f == NFUNCTIONS) {
        if (is_word(name, "normal") || is_word(name, "lognormal") || is_word(name, "gamma")) {
            FAIL(P, name->col, name->len, "%.*s is an objective, not a function. To fit it to one column, write y = middle, and objective %.*s on the next line.",
                 name->len, name->s, name->len, name->s);
            return -1;
        }
        FAIL(P, name->col, name->len, "unknown function %.*s. For a product, write %.*s*(...).", MIN(name->len, 60),
             name->s, MIN(name->len, 60), name->s);
        return -1;
    }
    Token open = P->t;
    if (!enter(P, &open)) return -1;
    next(P);
    int arg[3] = {-1, -1, -1}, n = 0;
    while (!P->failed && !(n == 0 && is_symbol(P, ')'))) {
        int v = FUNCTIONS[f].op == PE_IF && n == 0 ? parse_condition(P) : parse_sum(P);
        if (n < 3) arg[n] = v;
        n++;
        if (!is_symbol(P, ',')) break;
        next(P);
    }
    close_paren(P, &open);
    P->depth--;
    if (P->failed) return -1;
    if (n != FUNCTIONS[f].nargs) {
        FAIL(P, name->col, name->len, "%s takes %d argument%s, but %d given.", FUNCTIONS[f].name, FUNCTIONS[f].nargs,
             FUNCTIONS[f].nargs == 1 ? "" : "s", n);
        return -1;
    }
    return add_node(P, FUNCTIONS[f].op, arg[0], arg[1], arg[2], name);
}

static int parse_primary(Parser *P) {
    Token t = P->t;
    if (P->failed) return -1;
    if (t.kind == T_NUM) {
        f64 v;
        if (!pe_parse_number(t.s, (size_t)t.len, false, &v)) {
            const char *e = memchr(t.s, 'e', (size_t)t.len);
            if (!e) e = memchr(t.s, 'E', (size_t)t.len);
            const bool small = e ? e[1] == '-' : *t.s == '0' || *t.s == '.';
            FAIL(P, t.col, t.len, "This number is too %s.", small ? "small" : "large");
            return -1;
        }
        next(P);
        int n = add_node(P, PE_NUM, -1, -1, -1, &t);
        if (n >= 0) P->p->nodes[n].num = v;
        return n;
    }
    if (is_symbol(P, '(')) {
        if (!enter(P, &t)) return -1;
        next(P);
        int n = parse_sum(P);
        close_paren(P, &t);
        P->depth--;
        return n;
    }
    if (t.kind == T_NAME) {
        Token after = t;
        const char *s = t.s + t.len;
        while (s < P->end && (*s == ' ' || *s == '\t')) s++;
        if (s < P->end && *s == '(') {
            next(P);
            return parse_call(P, &after);
        }
        if (is_word(&t, PI)) {
            next(P);
            const int n = add_node(P, PE_NUM, -1, -1, -1, &t);
            if (n >= 0) P->p->nodes[n].num = 3.14159265358979323846;
            return n;
        }
        int id = use_name(P);
        if (id < 0) return -1;
        next(P);
        int n = add_node(P, PE_NAME, -1, -1, -1, &t);
        if (n >= 0) P->p->nodes[n].name = id;
        return n;
    }
    if (t.kind == T_BAD) FAIL(P, t.col, 1, "This character is not part of the model language. Use plain + - * / ^ ( ).");
    else FAIL(P, t.col, t.len, "expected a value here, such as a number or a name.");
    return -1;
}

static int parse_unary(Parser *P) {
    Token t = P->t;
    if (is_symbol(P, '-') || is_symbol(P, '+')) {
        if (!enter(P, &t)) return -1;
        next(P);
        int a = parse_unary(P);
        P->depth--;
        return *t.s == '+' ? a : add_node(P, PE_NEG, a, -1, -1, &t);
    }
    int base = parse_primary(P);
    if (P->failed || !is_symbol(P, '^')) return base;
    t = P->t;
    if (!enter(P, &t)) return -1;
    next(P);
    int power = parse_unary(P);
    P->depth--;
    return add_node(P, PE_POW, base, power, -1, &t);
}

static int parse_product(Parser *P) {
    int a = parse_unary(P);
    while (!P->failed && (is_symbol(P, '*') || is_symbol(P, '/'))) {
        Token t = P->t;
        next(P);
        int b = parse_unary(P);
        a = add_node(P, *t.s == '*' ? PE_MUL : PE_DIV, a, b, -1, &t);
    }
    return a;
}

static int parse_sum(Parser *P) {
    int a = parse_product(P);
    while (!P->failed && (is_symbol(P, '+') || is_symbol(P, '-'))) {
        Token t = P->t;
        next(P);
        int b = parse_product(P);
        a = add_node(P, *t.s == '+' ? PE_ADD : PE_SUB, a, b, -1, &t);
    }
    return a;
}

/* After a complete expression or statement nothing else may follow. */
static void expect_end(Parser *P) {
    const Token t = P->t, b = P->before;
    if (P->failed || t.kind == T_END) return;
    if (t.kind == T_SYMBOL && t.cmp != PE_NUM) FAIL(P, t.col, t.len, "A comparison can be used only inside if(...).");
    else if (t.kind == T_SYMBOL) FAIL(P, t.col, t.len, "unexpected %.*s here.", t.len, t.s);
    else if (t.kind == T_BAD) FAIL(P, t.col, 1, "This character is not part of the model language. Use plain + - * / ^ ( ).");
    else if (b.kind == T_NUM && b.len < 40 && t.len < 40)
        FAIL(P, t.col, t.len, "expected an operator here. To multiply, write %.*s*%.*s.", b.len, b.s, t.len, t.s);
    else FAIL(P, t.col, t.len, "expected an operator here. Write * to multiply.");
}

static void add_statement(Parser *P, PeStatement s) {
    if (P->failed) return;
    if (!grow((void **)&P->p->st, &P->cap_st, P->p->nst + 1, sizeof *P->p->st)) {
        FAIL(P, 0, 0, "Out of memory.");
        return;
    }
    P->p->st[P->p->nst++] = s;
}

static void expect_equals(Parser *P) {
    if (P->failed) return;
    if (is_symbol(P, '=')) next(P);
    else FAIL(P, P->t.col, P->t.len, "expected = here, as in y = a*x + b.");
}

static PeStatement statement(const Parser *P, PeStatementKind kind, const Token *at) {
    return (PeStatement){kind, -1, -1, -1, false, PE_LEAST_SQUARES, P->line_no, at->col, at->len};
}

static bool is_derivative(const Parser *P) {
    const char *s = P->t.s;
    return is_word(&P->t, "d") && s + 1 < P->end && s[1] == '(' && memchr(s, '/', (size_t)(P->end - s)) &&
           memchr(s, ')', (size_t)(P->end - s)) && ((const char *)memchr(s, ')', (size_t)(P->end - s)))[1] == '/';
}

static const struct { const char *word; PeObjective o; } OBJECTIVES[] = {
    {"least_squares", PE_LEAST_SQUARES}, {"normal", PE_NORMAL}, {"lognormal", PE_LOGNORMAL}, {"gamma", PE_GAMMA}};

bool pe_objective_known(const char *word) {
    for (int i = 0; i < ARRAY_LEN(OBJECTIVES); i++)
        if (!strcmp(word, OBJECTIVES[i].word)) return true;
    return false;
}

static void parse_objective(Parser *P) {
    PeStatement s = statement(P, PE_ST_OBJECTIVE, &P->t);
    next(P);
    Token t = P->t;
    if (is_word(&t, "poisson")) {
        FAIL(P, t.col, t.len, "This objective is not supported yet. Use least_squares, normal, lognormal or gamma.");
        return;
    }
    int k = 0;
    while (k < ARRAY_LEN(OBJECTIVES) && !is_word(&t, OBJECTIVES[k].word)) k++;
    if (k == ARRAY_LEN(OBJECTIVES)) {
        FAIL(P, t.col, t.len, "unknown objective. Use least_squares, normal, lognormal or gamma, such as: objective least_squares");
        return;
    }
    s.objective = OBJECTIVES[k].o;
    next(P);
    if (is_word(&P->t, "weights")) {
        if (s.objective != PE_LEAST_SQUARES) {
            FAIL(P, P->t.col, P->t.len, "Only least_squares takes weights.");
            return;
        }
        next(P);
        s.by_column = is_word(&P->t, "by_column");
        if (!s.by_column) s.weight_name = use_name(P);
        if (!P->failed) next(P);
    }
    expect_end(P);
    add_statement(P, s);
}

static void parse_line(Parser *P) {
    next(P);
    if (P->t.kind == T_END) return;
    const Token first = P->t;
    if (is_derivative(P) || is_word(&first, "init") || is_word(&first, "loglik")) {
        FAIL(P, first.col, first.len, "%s not supported yet.",
             is_word(&first, "loglik") ? "Custom likelihoods are" : "Differential equations are");
        return;
    }
    if (is_word(&first, "objective")) {
        parse_objective(P);
        return;
    }
    if (is_word(&first, "per_run")) {
        do {
            next(P);
            PeStatement s = statement(P, PE_ST_PER_RUN, &P->t);
            s.name = use_name(P);
            if (P->failed) return;
            add_statement(P, s);
            next(P);
        } while (is_symbol(P, ','));
        expect_end(P);
        return;
    }
    bool fixed = is_word(&first, "fixed");
    if (fixed) next(P);
    PeStatement s = statement(P, fixed ? PE_ST_FIXED : PE_ST_EQUATION, &P->t);
    s.name = use_name(P);
    if (P->failed) return;
    next(P);
    expect_equals(P);
    int first_node = P->p->nnode;
    s.node = parse_sum(P);
    expect_end(P);
    if (P->failed) return;
    if (fixed) {
        for (int i = first_node; i < P->p->nnode; i++) {
            const PeNode *n = &P->p->nodes[i];
            if (n->op == PE_NAME) {
                FAIL(P, n->col, n->len, "A fixed value must be a number, not a name.");
                return;
            }
        }
    }
    add_statement(P, s);
}

bool pe_parse(const char *src, size_t len, PeProgram *out, PeDiags *d) {
    memset(out, 0, sizeof *out);
    if (len > PE_MAX_SOURCE) {
        pe_diag_add(d, 0, 0, 0, "The model text is too long (%d bytes at most).", PE_MAX_SOURCE);
        return false;
    }
    if (len && memchr(src, 0, len)) {
        pe_diag_add(d, 0, 0, 0, "The model is not plain text.");
        return false;
    }
    Parser P = {.p = out, .d = d};
    const char *s = src, *end = src + len;
    while (s < end) {
        const char *eol = memchr(s, '\n', (size_t)(end - s));
        if (!eol) eol = end;
        P.line = s;
        P.end = eol;
        P.line_no++;
        P.depth = 0;
        P.failed = false;
        P.t = P.before = (Token){T_END, s, 0, 1, PE_NUM};
        parse_line(&P);
        if (out->nnode == PE_MAX_NODES && P.failed) break;
        s = eol + (eol < end);
    }
    return !P.any_error;
}

void pe_program_free(PeProgram *p) {
    free(p->nodes);
    free(p->st);
    free(p->names);
    memset(p, 0, sizeof *p);
}

int pe_subtree_first(const PeProgram *p, int node) {
    while (p->nodes[node].a >= 0) node = p->nodes[node].a;
    return node;
}

/* An infinite result that only means "too large to store", unlike 1/0 or log(0). */
static bool overflowed(PeOp op, f64 x, f64 y, f64 r) {
    if (!isinf(r)) return false;
    if (op == PE_DIV) return y != 0;
    if (op == PE_LOG || op == PE_LOG10 || op == PE_POW) return x != 0;
    return true;
}

static bool evaluate(const PeProgram *p, int node, const f64 *name_values, bool allow_overflow, f64 *out,
                     int *bad_node, f64 *largest) {
    *largest = 0;
    /* Children precede parents, so one forward pass does it. fault[] carries the first failure
     * upward, and if() drops the failures of the branch it does not take. */
    f64 v[PE_MAX_NODES];
    int fault[PE_MAX_NODES];
    const int first = pe_subtree_first(p, node);
    for (int i = first; i <= node; i++) {
        const PeNode *n = &p->nodes[i];
        const int a = n->a - first, b = n->b - first, c = n->c - first, k = i - first;
        const f64 x = n->a >= 0 ? v[a] : 0, y = n->b >= 0 ? v[b] : 0;
        f64 r = 0;
        int f = -1;
        if (n->a >= 0) f = fault[a];
        if (n->op != PE_IF) {
            if (f < 0 && n->b >= 0) f = fault[b];
        } else if (f < 0) {
            f = x != 0 ? fault[b] : fault[c];
        }
        switch (n->op) {
        case PE_NUM: r = n->num; break;
        case PE_NAME: r = name_values[n->name]; break;
        case PE_NEG: r = -x; break;
        case PE_ADD: r = x + y; break;
        case PE_SUB: r = x - y; break;
        case PE_MUL: r = x * y; break;
        case PE_DIV: r = x / y; break;
        case PE_POW: r = pow(x, y); break;
        case PE_EXP: r = exp(x); break;
        case PE_LOG: r = log(x); break;
        case PE_LOG10: r = log10(x); break;
        case PE_SQRT: r = sqrt(x); break;
        case PE_SIN: r = sin(x); break;
        case PE_COS: r = cos(x); break;
        case PE_TAN: r = tan(x); break;
        case PE_TANH: r = tanh(x); break;
        case PE_ABS: r = fabs(x); break;
        case PE_MIN: r = MIN(x, y); break;
        case PE_MAX: r = MAX(x, y); break;
        case PE_IF: r = x != 0 ? y : v[c]; break;
        case PE_LT: r = x < y; break;
        case PE_LE: r = x <= y; break;
        case PE_GT: r = x > y; break;
        case PE_GE: r = x >= y; break;
        }
        v[k] = r;
        fault[k] = f >= 0 ? f : isfinite(r) || (allow_overflow && overflowed(n->op, x, y, r)) ? -1 : i;
        if (fault[k] < 0 && isfinite(r) && fabs(r) > *largest) *largest = fabs(r);
    }
    if (fault[node - first] >= 0) {
        *bad_node = fault[node - first];
        return false;
    }
    *out = v[node - first];
    return true;
}

bool pe_direct_eval(const PeProgram *p, int node, const f64 *name_values, f64 *out, int *bad_node) {
    f64 largest;
    return evaluate(p, node, name_values, false, out, bad_node, &largest);
}

bool pe_direct_eval_scaled(const PeProgram *p, int node, const f64 *name_values, f64 *out, int *bad_node,
                           f64 *largest) {
    return evaluate(p, node, name_values, true, out, bad_node, largest);
}
