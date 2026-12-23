#include "core/math.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Proportions of the Computer Modern fonts, in em. */
#define ASCENT 0.70f
#define DESCENT 0.20f
#define AXIS 0.25f /* height of a minus sign, where fraction lines and tall brackets are centred */
#define LINE 0.045f
#define THIN 0.17f
#define MEDIUM 0.22f
#define THICK 0.28f

typedef struct {
    f32 w, up, down;
} Box;

/* How tightly an expression holds together, loosest first. */
enum { CASES, SUM, PRODUCT, POWER, ATOM };

enum { DEEPEST = 100 }; /* levels in a tree; what is deeper is refused */

typedef struct {
    const PeProgram *p;
    const PeMathMeasure *measure;
    const char (*values)[PE_NAME_CAP];
    PeMath *out;
    f32 size;
    int style; /* 0 for the main line, then smaller for fractions in fractions, and exponents */
    f32 nucleus; /* width of the last name without its subscript, where an exponent goes */
    bool failed;
} Layout;

static f32 em(const Layout *l) {
    static const f32 scale[] = {1, 1, 0.75f, 0.6f};
    return l->size * scale[l->style];
}

/* ---- placing things ------------------------------------------------------------- */

static void add(Layout *l, PeMathItem item) {
    PeMath *m = l->out;
    if (m->n == m->cap) {
        const int cap = m->cap ? 2 * m->cap : 32;
        PeMathItem *items = realloc(m->items, (size_t)cap * sizeof *items);
        if (!items) {
            l->failed = true;
            return;
        }
        m->items = items;
        m->cap = cap;
    }
    m->items[m->n++] = item;
}

static void shift(Layout *l, int from, f32 x, f32 y) {
    for (int i = from; i < l->out->n; i++) {
        l->out->items[i].x += x;
        l->out->items[i].y += y;
    }
}

/* Put box b, whose items start at from, to the right of a, moved down by dy. */
static void append(Layout *l, Box *a, int from, Box b, f32 dy) {
    shift(l, from, a->w, dy);
    a->w += b.w;
    a->up = fmaxf(a->up, b.up - dy);
    a->down = fmaxf(a->down, b.down + dy);
}

static Box glyphs(Layout *l, PeMathFont font, const char *text, f32 size) {
    PeMathItem item = {false, font, 0, 0, l->measure->width(l->measure->user, font, size, text), size, ""};
    snprintf(item.text, sizeof item.text, "%s", text);
    add(l, item);
    return (Box){item.w, ASCENT * size, DESCENT * size};
}

static void put(Layout *l, Box *a, PeMathFont font, const char *text) {
    const int from = l->out->n;
    append(l, a, from, glyphs(l, font, text, em(l)), 0);
}

static void sign_between(Layout *l, Box *a, const char *text, f32 space) {
    if (l->style >= 2) space *= 0.5f;
    a->w += space * em(l);
    put(l, a, PE_MATH_ROMAN, text);
    a->w += space * em(l);
}

static void rule(Layout *l, f32 x, f32 y, f32 w) {
    add(l, (PeMathItem){true, PE_MATH_ROMAN, x, y, w, LINE * em(l), ""});
}

/* A bracket, bar or root at least height tall. Returns its box around its own middle line. */
static Box tall(Layout *l, const char *text, f32 height) {
    const f32 size = em(l);
    if (height <= 1.1f * size) {
        Box b = glyphs(l, PE_MATH_ROMAN, text, size);
        b.up = 0.75f * size;
        b.down = 0.25f * size;
        return b;
    }
    if (*text == '|') {
        add(l, (PeMathItem){true, PE_MATH_ROMAN, 0.1f * size, 0, LINE * size, height, ""});
        return (Box){0.25f * size, height / 2, height / 2};
    }
    const bool most = height > 2.1f * size;
    const f32 scaled = height / (most ? 3.0f : 1.8f);
    Box b = glyphs(l, most ? PE_MATH_TALLEST : PE_MATH_TALL, text, scaled);
    b.up = (most ? 1.75f : 1.15f) * scaled;
    b.down = (most ? 1.25f : 0.65f) * scaled;
    return b;
}

/* Brackets around what was placed since from; either may be missing. */
static Box bracket(Layout *l, int from, Box inner, const char *open, const char *close) {
    const f32 axis = AXIS * em(l);
    const f32 full = 2 * fmaxf(inner.up - axis, inner.down + axis);
    const f32 height = fmaxf(0.9f * full, full - 0.5f * em(l));
    Box all = {0, inner.up, inner.down};
    const char *const sides[] = {open, close};
    for (int i = 0; i < 2; i++) {
        if (i == 1) all.w += inner.w;
        if (!sides[i]) continue;
        const int at = l->out->n;
        const Box b = tall(l, sides[i], height);
        const f32 dy = (b.up - b.down) / 2 - axis;
        if (i == 0) {
            for (int k = from; k < at; k++) l->out->items[k].x += b.w;
            /* keep the reading order: the opening bracket goes before what it holds */
            if (!l->failed) {
                const PeMathItem opening = l->out->items[at];
                memmove(l->out->items + from + 1, l->out->items + from, (size_t)(at - from) * sizeof opening);
                l->out->items[from] = opening;
                l->out->items[from].y += dy;
            }
            all.w = b.w;
            all.up = fmaxf(all.up, b.up - dy);
            all.down = fmaxf(all.down, b.down + dy);
        } else {
            append(l, &all, at, b, dy);
        }
    }
    return all;
}

/* ---- names and numbers ------------------------------------------------------------- */

static const struct {
    const char *name, *letter;
} GREEK[] = {
    {"alpha", "α"}, {"beta", "β"}, {"gamma", "γ"}, {"delta", "δ"}, {"epsilon", "ε"}, {"zeta", "ζ"}, {"eta", "η"},
    {"theta", "θ"}, {"iota", "ι"}, {"kappa", "κ"}, {"lambda", "λ"}, {"mu", "μ"}, {"nu", "ν"}, {"xi", "ξ"},
    {"rho", "ρ"}, {"sigma", "σ"}, {"tau", "τ"}, {"upsilon", "υ"}, {"phi", "φ"}, {"chi", "χ"}, {"psi", "ψ"}, {"omega", "ω"},
    {"Gamma", "Γ"}, {"Delta", "Δ"}, {"Theta", "Θ"}, {"Lambda", "Λ"}, {"Xi", "Ξ"}, {"Pi", "Π"}, {"Sigma", "Σ"},
    {"Upsilon", "Υ"}, {"Phi", "Φ"}, {"Psi", "Ψ"}, {"Omega", "Ω"},
};

static const char *greek(const char *s) {
    for (int i = 0; i < ARRAY_LEN(GREEK); i++)
        if (!strcmp(GREEK[i].name, s)) return GREEK[i].letter;
    return NULL;
}

/* k_a is k with subscript a, and k0 is k with subscript 0. log_n stays as it is: with a
 * subscript it would read as a logarithm to the base n. */
typedef struct {
    char base[PE_NAME_CAP], sub[PE_NAME_CAP];
    bool word; /* the base has several letters, so it cannot stand right next to another name */
} Name;

static Name split_name(const char *name) {
    Name n = {.word = false};
    snprintf(n.base, sizeof n.base, "%s", name);
    char *cut = strchr(n.base, '_');
    if (cut) {
        *cut = 0;
        if (!cut[1] || pe_word_reserved(n.base)) {
            *cut = '_';
        } else {
            snprintf(n.sub, sizeof n.sub, "%s", cut + 1);
            for (char *c = n.sub; *c; c++)
                if (*c == '_') *c = ',';
        }
    }
    if (!n.sub[0]) { /* digits after a single letter */
        const size_t digits = strcspn(n.base, "0123456789");
        char letters[PE_NAME_CAP];
        snprintf(letters, sizeof letters, "%.*s", (int)digits, n.base);
        if (strspn(n.base + digits, "0123456789") == strlen(n.base + digits) && (digits == 1 || greek(letters))) {
            snprintf(n.sub, sizeof n.sub, "%s", n.base + digits);
            n.base[digits] = 0;
        }
    }
    const char *g = greek(n.base);
    if (g) snprintf(n.base, sizeof n.base, "%s", g);
    else n.word = n.base[1] != 0;
    return n;
}

static Box put_name(Layout *l, const char *name) {
    const Name n = split_name(name);
    Box a = {0};
    put(l, &a, n.word ? PE_MATH_ROMAN : PE_MATH_ITALIC, n.base);
    l->nucleus = a.w;
    if (n.sub[0]) {
        const int from = l->out->n;
        const f32 size = em(l);
        const char *g = greek(n.sub);
        append(l, &a, from, glyphs(l, g ? PE_MATH_ITALIC : PE_MATH_ROMAN, g ? g : n.sub, 0.7f * size), 0.22f * size);
        a.w += 0.04f * size;
    }
    return a;
}

/* The number a node shows, without its sign, or NULL when it is not a number. */
static const char *number_text(const Layout *l, const PeNode *n, char *buf, size_t cap, bool *negative) {
    if (n->op == PE_NUM) snprintf(buf, cap, "%.10g", n->num);
    else if (n->op == PE_NAME && l->values && l->values[n->name][0]) snprintf(buf, cap, "%s", l->values[n->name]);
    else return NULL;
    *negative = *buf == '-';
    if (*negative) memmove(buf, buf + 1, strlen(buf));
    return buf;
}

static bool is_pi(const PeNode *n) { return n->op == PE_NUM && n->num == 3.14159265358979323846; }

/* 3.1e-07 is written 3.1 × 10 to the power −7. */
static Box put_number(Layout *l, const char *text) {
    char digits[PE_NAME_CAP], power[PE_NAME_CAP];
    Box a = {0};
    const char *e = strchr(text, 'e');
    snprintf(digits, sizeof digits, "%.*s", e ? (int)(e - text) : (int)strlen(text), text);
    put(l, &a, PE_MATH_ROMAN, digits);
    if (!e) return a;
    sign_between(l, &a, "×", THIN);
    put(l, &a, PE_MATH_ROMAN, "10");
    const int exponent = atoi(e + 1), from = l->out->n;
    snprintf(power, sizeof power, "%s%d", exponent < 0 ? "−" : "", abs(exponent));
    append(l, &a, from, glyphs(l, PE_MATH_ROMAN, power, 0.75f * em(l)), -0.41f * em(l));
    return a;
}

/* ---- expressions --------------------------------------------------------------------- */

/* Signs are moved to the front of a product, so that a + (−2)·x reads a − 2x. */
static bool negative(const Layout *l, int i) {
    const PeNode *n = &l->p->nodes[i];
    char buf[PE_NAME_CAP];
    bool minus = false;
    if (n->op == PE_NEG) return !negative(l, n->a);
    if (n->op == PE_MUL || n->op == PE_DIV) return negative(l, n->a) != negative(l, n->b);
    return number_text(l, n, buf, sizeof buf, &minus) && minus;
}

/* The tightness of a node without its sign. */
static int level(const Layout *l, int i) {
    const PeNode *n = &l->p->nodes[i];
    char buf[PE_NAME_CAP];
    bool minus;
    switch (n->op) {
    case PE_NEG: return level(l, n->a);
    case PE_IF: return CASES;
    case PE_ADD:
    case PE_SUB: return SUM;
    case PE_MUL:
    case PE_DIV: return PRODUCT;
    case PE_POW:
    case PE_EXP: return POWER;
    default: return number_text(l, n, buf, sizeof buf, &minus) && strchr(buf, 'e') ? PRODUCT : ATOM;
    }
}

static Box unsigned_node(Layout *l, int i);

/* A node without its sign, in brackets when it is looser than its place allows. */
static Box inside(Layout *l, int i, int tightness) {
    const int from = l->out->n;
    const Box b = unsigned_node(l, i);
    return level(l, i) < tightness ? bracket(l, from, b, "(", ")") : b;
}

/* A node with its sign. */
static Box whole(Layout *l, int i) {
    if (!negative(l, i)) return unsigned_node(l, i);
    Box a = {0};
    put(l, &a, PE_MATH_ROMAN, "−");
    const int from = l->out->n;
    append(l, &a, from, inside(l, i, PRODUCT), 0);
    return a;
}

/* A node as something to raise to a power. */
static Box power_base(Layout *l, int i) {
    const int from = l->out->n;
    if (!negative(l, i)) return inside(l, i, ATOM);
    return bracket(l, from, whole(l, i), "(", ")");
}

static Box fraction(Layout *l, int top, int bottom) {
    const int style = l->style, start = l->out->n;
    const f32 size = em(l), axis = AXIS * size;
    if (style >= 2) { /* in an exponent it would be too small to read: a/b instead */
        Box flat = inside(l, top, PRODUCT);
        put(l, &flat, PE_MATH_ROMAN, "/");
        const int from = l->out->n;
        append(l, &flat, from, inside(l, bottom, POWER), 0);
        return flat;
    }
    l->style = MIN(style + 1, 3);
    const Box a = unsigned_node(l, top);
    l->style = style;
    const int line = l->out->n;
    rule(l, 0, 0, 0);
    const int below = l->out->n;
    l->style = MIN(style + 1, 3);
    const Box b = unsigned_node(l, bottom);
    l->style = style;
    const f32 gap = (style ? 0.10f : 0.14f) * size, side = 0.08f * size, w = fmaxf(a.w, b.w) + 0.2f * size;
    const f32 up = axis + gap + a.down, down = gap + b.up - axis;
    if (l->failed) return (Box){0};
    for (int k = start; k < line; k++) {
        l->out->items[k].x += side + (w - a.w) / 2;
        l->out->items[k].y -= up;
    }
    l->out->items[line].x = side;
    l->out->items[line].y = -axis;
    l->out->items[line].w = w;
    shift(l, below, side + (w - b.w) / 2, down);
    return (Box){w + 2 * side, up + a.up, down + b.down};
}

/* Raise the node exponent to the right of a base that starts at the current box. */
static void raise(Layout *l, Box *a, f32 nucleus, int exponent) {
    const int style = l->style, from = l->out->n;
    const f32 size = em(l), right = a->w;
    l->style = MIN(MAX(style, 1) + 1, 3);
    const Box b = whole(l, exponent);
    l->style = style;
    const f32 lift = fmaxf(fmaxf(0.41f * size, a->up - 0.35f * size), b.down + 0.16f * size);
    a->w = nucleus + 0.03f * size;
    append(l, a, from, b, -lift);
    a->w = fmaxf(a->w, right);
}

static Box power(Layout *l, const PeNode *n) {
    l->nucleus = 0;
    Box a = power_base(l, n->a);
    char buf[PE_NAME_CAP];
    bool minus;
    const PeNode *base = &l->p->nodes[n->a];
    const bool name = base->op == PE_NAME && !number_text(l, base, buf, sizeof buf, &minus);
    raise(l, &a, name ? l->nucleus : a.w, n->b); /* above the subscript of a name */
    return a;
}

static Box root(Layout *l, int i) {
    const int from = l->out->n;
    const f32 size = em(l), gap = 0.12f * size;
    const Box inner = whole(l, i);
    const int sign = l->out->n;
    const Box b = tall(l, "√", inner.up + inner.down + gap);
    const f32 top = inner.up + gap;
    if (l->failed) return (Box){0};
    PeMathItem glyph = l->out->items[sign];
    glyph.y = b.up - top;
    shift(l, from, b.w, 0);
    memmove(l->out->items + from + 1, l->out->items + from, (size_t)(sign - from) * sizeof glyph);
    l->out->items[from] = glyph;
    rule(l, b.w, -top + LINE * size / 2, inner.w + 0.06f * size);
    if (l->failed) return (Box){0};
    const PeMathItem line = l->out->items[l->out->n - 1]; /* read the line before what is under it */
    memmove(l->out->items + from + 2, l->out->items + from + 1, (size_t)(sign - from) * sizeof line);
    l->out->items[from + 1] = line;
    return (Box){b.w + inner.w + 0.1f * size, top + LINE * size, fmaxf(inner.down, b.down + glyph.y)};
}

static Box call(Layout *l, const PeNode *n, const char *name, const char *sub) {
    Box a = {0};
    put(l, &a, PE_MATH_ROMAN, name);
    if (sub) {
        const int from = l->out->n;
        append(l, &a, from, glyphs(l, PE_MATH_ROMAN, sub, 0.7f * em(l)), 0.22f * em(l));
    }
    const int from = l->out->n;
    Box b = whole(l, n->a);
    if (n->b >= 0) {
        put(l, &b, PE_MATH_ROMAN, ",");
        b.w += THIN * em(l);
        const int second = l->out->n;
        append(l, &b, second, whole(l, n->b), 0);
    }
    append(l, &a, from, bracket(l, from, b, "(", ")"), 0);
    return a;
}

/* Does a factor start with a digit, or is it only a number? */
static bool starts_with_digit(const Layout *l, int i) {
    char buf[PE_NAME_CAP];
    bool minus;
    const PeNode *n = &l->p->nodes[i];
    while (n->op == PE_NEG || n->op == PE_MUL || n->op == PE_POW) {
        if (n->op == PE_POW && (level(l, n->a) < ATOM || negative(l, n->a))) return false;
        n = &l->p->nodes[n->a];
    }
    return !is_pi(n) && number_text(l, n, buf, sizeof buf, &minus);
}
static bool is_number(const Layout *l, int i) {
    const PeNode *n = &l->p->nodes[i];
    while (n->op == PE_NEG) n = &l->p->nodes[n->a];
    return (n->op == PE_NUM || n->op == PE_NAME) && starts_with_digit(l, i);
}
static bool is_word(const Layout *l, int i) {
    const PeNode *n = &l->p->nodes[i];
    while (n->op == PE_NEG || n->op == PE_POW) n = &l->p->nodes[n->a];
    return n->op == PE_NAME && !(l->values && l->values[n->name][0]) && split_name(l->p->names[n->name]).word;
}

/* Factors stand side by side, with a sign where they would otherwise run together. */
static void factors(Layout *l, Box *a, int i, int *before) {
    const PeNode *n = &l->p->nodes[i];
    if (n->op == PE_NEG) {
        factors(l, a, n->a, before);
        return;
    }
    if (n->op == PE_MUL) {
        factors(l, a, n->a, before);
        factors(l, a, n->b, before);
        return;
    }
    if (*before >= 0) {
        const bool digit = starts_with_digit(l, i);
        if (digit && is_number(l, *before)) sign_between(l, a, "×", MEDIUM);
        else if (digit || (is_word(l, i) && !is_number(l, *before)) || (is_word(l, *before) && level(l, i) >= POWER))
            sign_between(l, a, "⋅", THIN);
        else a->w += THIN * em(l);
    }
    const int from = l->out->n;
    /* a/b beside another factor could be read as dividing by both */
    append(l, a, from, inside(l, i, l->style >= 2 && n->op == PE_DIV ? POWER : PRODUCT), 0);
    *before = i;
}

/* if(test, a, b) as a list of cases; an if in the last place adds more cases. */
static Box cases(Layout *l, int i) {
    int first[DEEPEST + 1], second[DEEPEST + 1], rows = 0; /* where each row and its test begin */
    f32 value_w[DEEPEST + 1], widest = 0, height = 0, w = 0;
    const int from = l->out->n, style = l->style;
    const f32 size = em(l);
    l->style = MAX(style, 1);
    for (int at = i; at >= 0 && rows <= DEEPEST; rows++) {
        const PeNode *n = &l->p->nodes[at];
        const bool test = n->op == PE_IF;
        first[rows] = l->out->n;
        Box row = whole(l, test ? n->b : at);
        value_w[rows] = row.w;
        widest = fmaxf(widest, row.w);
        second[rows] = l->out->n;
        put(l, &row, PE_MATH_ROMAN, test ? "if" : "otherwise");
        if (test) {
            row.w += MEDIUM * size;
            const int cond = l->out->n;
            append(l, &row, cond, whole(l, n->a), 0);
        }
        w = fmaxf(w, row.w - value_w[rows]);
        if (rows) height += 0.25f * size;
        shift(l, first[rows], 0, height + row.up);
        height += row.up + row.down;
        at = test ? n->c : -1;
    }
    l->style = style;
    if (l->failed) return (Box){0};
    for (int r = 0; r < rows; r++) /* line the tests up */
        for (int k = second[r]; k < (r + 1 < rows ? first[r + 1] : l->out->n); k++)
            l->out->items[k].x += widest - value_w[r] + size;
    const f32 up = height / 2 + AXIS * size;
    shift(l, from, 0.1f * size, -up);
    return bracket(l, from, (Box){widest + size + w + 0.15f * size, up, height - up}, "{", NULL);
}

static Box between(Layout *l, const PeNode *n, const char *sign) {
    Box a = whole(l, n->a);
    sign_between(l, &a, sign, THICK);
    const int from = l->out->n;
    append(l, &a, from, whole(l, n->b), 0);
    return a;
}

static Box unsigned_node(Layout *l, int i) {
    const PeNode *n = &l->p->nodes[i];
    Box a = {0};
    int from = l->out->n;
    if (l->failed) return a;
    switch (n->op) {
    case PE_NUM:
    case PE_NAME: {
        char buf[PE_NAME_CAP];
        bool minus;
        if (is_pi(n)) put(l, &a, PE_MATH_ITALIC, "π");
        else if (number_text(l, n, buf, sizeof buf, &minus)) return put_number(l, buf);
        else return put_name(l, l->p->names[n->name]);
        return a;
    }
    case PE_NEG: return unsigned_node(l, n->a);
    case PE_ADD:
    case PE_SUB: {
        if (negative(l, n->a) || level(l, n->a) >= SUM) a = whole(l, n->a);
        else a = bracket(l, from, whole(l, n->a), "(", ")");
        const bool minus = (n->op == PE_SUB) != negative(l, n->b);
        sign_between(l, &a, minus ? "−" : "+", MEDIUM);
        from = l->out->n;
        append(l, &a, from, inside(l, n->b, minus ? PRODUCT : SUM), 0);
        return a;
    }
    case PE_MUL: {
        int before = -1;
        factors(l, &a, i, &before);
        return a;
    }
    case PE_DIV: return fraction(l, n->a, n->b);
    case PE_POW: return power(l, n);
    case PE_EXP:
        put(l, &a, PE_MATH_ROMAN, "e");
        raise(l, &a, a.w, n->a);
        return a;
    case PE_SQRT: return root(l, n->a);
    case PE_ABS: return bracket(l, from, whole(l, n->a), "|", "|");
    case PE_LOG: return call(l, n, "ln", NULL);
    case PE_LOG10: return call(l, n, "log", "10");
    case PE_SIN: return call(l, n, "sin", NULL);
    case PE_COS: return call(l, n, "cos", NULL);
    case PE_TAN: return call(l, n, "tan", NULL);
    case PE_TANH: return call(l, n, "tanh", NULL);
    case PE_MIN: return call(l, n, "min", NULL);
    case PE_MAX: return call(l, n, "max", NULL);
    case PE_IF: return cases(l, i);
    case PE_LT: return between(l, n, "<");
    case PE_LE: return between(l, n, "≤");
    case PE_GT: return between(l, n, ">");
    case PE_GE: return between(l, n, "≥");
    }
    return a;
}

/* ---- the equation ----------------------------------------------------------------------- */

/* A long sum is a deep tree too. Children come before their parents, so no recursion is needed. */
static bool shallow(const PeProgram *p, int node) {
    const int first = pe_subtree_first(p, node);
    u8 *depth = calloc((size_t)(node - first + 1), 1);
    if (!depth) return false;
    bool ok = true;
    for (int i = first; i <= node && ok; i++) {
        const PeNode *n = &p->nodes[i];
        const int child[] = {n->a, n->b, n->c};
        for (int k = 0; k < 3; k++)
            if (child[k] >= 0) depth[i - first] = MAX(depth[i - first], (u8)(depth[child[k] - first] + 1));
        ok = depth[i - first] < DEEPEST;
    }
    free(depth);
    return ok;
}

static Box change_of(Layout *l, const char *name) {
    Box a = {0};
    put(l, &a, PE_MATH_ROMAN, "∂");
    const int from = l->out->n;
    append(l, &a, from, put_name(l, name), 0);
    return a;
}

bool pe_math_equation(PeMath *out, const PeMathMeasure *measure, f32 size, const char *name, const char *by,
                      const PeProgram *p, int node, const char (*values)[PE_NAME_CAP]) {
    pe_math_free(out);
    if (!shallow(p, node)) return false;
    Layout l = {.p = p, .measure = measure, .values = values, .out = out, .size = size};
    Box all = {0};
    if (by) { /* as fraction(), for two names */
        const f32 axis = AXIS * size, gap = 0.14f * size;
        const Box a = change_of(&l, name);
        const int line = out->n;
        rule(&l, 0, -axis, 0);
        const Box b = change_of(&l, by);
        const f32 w = fmaxf(a.w, b.w) + 0.2f * size, up = axis + gap + a.down, down = gap + b.up - axis;
        if (!l.failed) {
            for (int i = 0; i < line; i++) {
                out->items[i].x += (w - a.w) / 2;
                out->items[i].y -= up;
            }
            out->items[line].w = w;
            shift(&l, line + 1, (w - b.w) / 2, down);
        }
        all = (Box){w, up + a.up, down + b.down};
    } else {
        all = put_name(&l, name);
    }
    sign_between(&l, &all, "=", THICK);
    const int from = out->n;
    append(&l, &all, from, whole(&l, node), 0);
    if (l.failed) {
        pe_math_free(out);
        return false;
    }
    out->w = all.w;
    out->up = all.up;
    out->down = all.down;
    return true;
}

void pe_math_free(PeMath *m) {
    free(m->items);
    memset(m, 0, sizeof *m);
}
