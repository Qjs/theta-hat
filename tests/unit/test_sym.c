#include "core/lang.h"
#include "suites.h"
#include "sym/sym.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    PeProgram p;
    PeModel m;
    PeTape t;
    char **text;
    PeDiags d;
    bool ok;
} Sym;

/* Columns x, u, v are inputs when used. */
static void compile(Sym *s, const char *src) {
    static const char *cols[] = {"x", "u", "v", "y"};
    memset(s, 0, sizeof *s);
    bool parsed = pe_parse(src, strlen(src), &s->p, &s->d) && pe_model_build(&s->p, cols, 4, &s->m, &s->d, NULL);
    TEST_ASSERT_TRUE_MESSAGE(parsed, s->d.n ? s->d.items[0].msg : src);
    s->ok = pe_sym_compile(&s->m, &s->t, &s->text, &s->d);
    if (s->ok) TEST_ASSERT_TRUE(pe_tape_validate(&s->t));
}
static void drop(Sym *s) {
    pe_sym_free_text(s->text, s->m.neq * s->m.nparam);
    pe_tape_free(&s->t);
    pe_model_free(&s->m);
    pe_program_free(&s->p);
}
static int slot(const Sym *s, const char *name) {
    const PeSymbol *y = pe_model_find(&s->m, name);
    TEST_ASSERT_NOT_NULL_MESSAGE(y, name);
    return y->role == PE_INPUT ? y->slot : s->m.ninput + y->slot;
}
/* Value, or derivative by name, of the last equation (the one others feed into). */
static double at(const Sym *s, const double *in, const char *by) {
    double *out = malloc((size_t)s->t.nout * sizeof *out), *reg = malloc((size_t)pe_tape_nreg(&s->t) * sizeof *reg);
    pe_tape_eval(&s->t, in, out, reg);
    double v = out[pe_model_find(&s->m, "y")->slot * (1 + s->m.nparam) + (by ? 1 + pe_model_find(&s->m, by)->slot : 0)];
    free(out);
    free(reg);
    return v;
}

static void test_sym_known_derivatives(void) {
    Sym s;
    compile(&s, "y = a*exp(-b*x)");
    TEST_ASSERT_TRUE(s.ok);
    double in[3];
    in[slot(&s, "x")] = 2;
    in[slot(&s, "a")] = 3;
    in[slot(&s, "b")] = 0.5;
    const double e = exp(-1);
    TEST_ASSERT_DOUBLE_WITHIN(1e-14, 3 * e, at(&s, in, NULL));
    TEST_ASSERT_DOUBLE_WITHIN(1e-14, e, at(&s, in, "a"));
    TEST_ASSERT_DOUBLE_WITHIN(1e-14, -6 * e, at(&s, in, "b"));
    drop(&s);
}

static void test_sym_chain_through_subequations(void) {
    Sym s;
    compile(&s, "y = k*x\nk = c^2 + q\nq = 3*c\nfixed z = 4");
    TEST_ASSERT_TRUE(s.ok);
    double in[2];
    in[slot(&s, "x")] = 2;
    in[slot(&s, "c")] = 5;
    TEST_ASSERT_DOUBLE_WITHIN(1e-13, 80, at(&s, in, NULL));
    TEST_ASSERT_DOUBLE_WITHIN(1e-13, 26, at(&s, in, "c"));
    drop(&s);
}

static void test_sym_zero_base_power(void) {
    const char *models[] = {"y = a*x^n", "y = a*(x/c)^n", "y = a*x^n/(c^n + x^n)", "y = a*x^(n+1)"};
    for (int k = 0; k < 4; k++) {
        Sym s;
        compile(&s, models[k]);
        TEST_ASSERT_TRUE(s.ok);
        double in[4] = {0};
        in[slot(&s, "x")] = 0;
        in[slot(&s, "a")] = 2;
        in[slot(&s, "n")] = 1.5;
        if (k == 1 || k == 2) in[slot(&s, "c")] = 3;
        TEST_ASSERT_TRUE_MESSAGE(at(&s, in, NULL) == 0, models[k]);
        TEST_ASSERT_TRUE_MESSAGE(at(&s, in, "a") == 0, models[k]);
        TEST_ASSERT_TRUE_MESSAGE(at(&s, in, "n") == 0, models[k]);
        drop(&s);
    }
    /* The user's own x*log(x) stays undefined at 0. */
    Sym s;
    compile(&s, "y = a*x*log(x)");
    double in[2];
    in[slot(&s, "x")] = 0;
    in[slot(&s, "a")] = 2;
    TEST_ASSERT_FALSE(isfinite(at(&s, in, NULL)));
    drop(&s);
}

static void branch(const char *src, double x, double a, double value, double slope) {
    Sym s;
    compile(&s, src);
    TEST_ASSERT_TRUE_MESSAGE(s.ok, src);
    double in[2];
    in[slot(&s, "x")] = x;
    in[slot(&s, "a")] = a;
    TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-14, value, at(&s, in, NULL), src);
    TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-14, slope, at(&s, in, "a"), src);
    drop(&s);
}

static void test_sym_branches(void) {
    branch("y = abs(a*x)", 2, 3, 6, 2);
    branch("y = abs(a*x)", 2, -3, 6, -2);
    branch("y = min(a, x)", 2, 1, 1, 1);
    branch("y = min(a, x)", 2, 5, 2, 0);
    branch("y = max(a, x)", 2, 5, 5, 1);
    branch("y = max(a, x)", 2, 1, 2, 0);
    branch("y = if(x < a, a^2, log(a - x))", 2, 3, 9, 6);
    branch("y = if(x >= a, 7*a, a)", 2, 2, 14, 7);
    branch("y = if(1 < 2, a, x)", 2, 4, 4, 1);
}

static void test_sym_no_exceptions_escape(void) {
    const char *bad[] = {"y = a*sqrt(-1)", "y = a/(2-2)", "y = a*log(0)"};
    for (int i = 0; i < 3; i++) {
        Sym s;
        compile(&s, bad[i]);
        TEST_ASSERT_FALSE_MESSAGE(s.ok, bad[i]);
        TEST_ASSERT_GREATER_THAN_INT(0, s.d.n);
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(s.d.items[0].msg, "y"), s.d.items[0].msg);
        drop(&s);
    }
}

static void test_sym_refuses_explosive_models(void) {
    char src[4096] = "y = q0\nq40 = a*x\n";
    for (int i = 0; i < 40; i++) sprintf(src + strlen(src), "q%d = q%d*q%d + 1\n", i, i + 1, i + 1);
    Sym s;
    compile(&s, src);
    TEST_ASSERT_FALSE(s.ok);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(s.d.items[0].msg, "too large"), s.d.items[0].msg);
    drop(&s);
}

/* ---- random models ------------------------------------------------------- */
static unsigned long long seed;
static double rnd(void) {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return (double)(seed >> 11) / 9007199254740992.0;
}
static void grow(char *s, int depth) {
    static const char *names[] = {"x", "u", "v", "a", "b", "c", "k"};
    static const char *funcs[] = {"exp", "log", "log10", "sqrt", "sin", "cos", "tan", "tanh", "abs"};
    if (depth == 0 || rnd() < 0.15) {
        if (rnd() < 0.2) sprintf(s + strlen(s), "%.3g", 0.1 + 3 * rnd());
        else strcat(s, names[(int)(rnd() * 7)]);
        return;
    }
    double r = rnd();
    if (r < 0.55) {
        strcat(s, "(");
        grow(s, depth - 1);
        strncat(s, &"+-*/^"[(int)(rnd() * 5)], 1);
        grow(s, depth - 1);
        strcat(s, ")");
    } else if (r < 0.85) {
        strcat(strcat(s, funcs[(int)(rnd() * 9)]), "(");
        grow(s, depth - 1);
        strcat(s, ")");
    } else if (r < 0.93) {
        strcat(s, rnd() < 0.5 ? "min(" : "max(");
        grow(s, depth - 1);
        strcat(s, ",");
        grow(s, depth - 1);
        strcat(s, ")");
    } else {
        strcat(s, "if(");
        grow(s, depth - 1);
        strcat(s, rnd() < 0.5 ? "<" : ">=");
        grow(s, depth - 1);
        strcat(s, ",");
        grow(s, depth - 1);
        strcat(s, ",-");
        grow(s, depth - 1);
        strcat(s, ")");
    }
}

static void test_sym_random_models(void) {
    int compared = 0, printed = 0;
    for (int i = 1; i <= 500; i++) {
        seed = 0x9E3779B97F4A7C15ull * (unsigned long long)i;
        char src[8192] = "y = (a+b+c+k)*0 + "; /* every parameter always exists */
        grow(src, 1 + (int)(rnd() * 5.99));
        Sym s;
        compile(&s, src);
        if (!s.ok) { /* constant subexpressions such as log(0.2-3) may have no value */
            drop(&s);
            continue;
        }
        double in[7];
        for (int k = 0; k < 7; k++) in[k] = 0.2 + 1.5 * rnd();
        const double f = at(&s, in, NULL);
        int bad;
        double own[8], direct;
        for (int n = 0; n < s.p.nname; n++) own[n] = pe_model_find(&s.m, s.p.names[n])->role == PE_EQUATION ? 0 : in[slot(&s, s.p.names[n])];
        const bool defined = pe_direct_eval(&s.p, s.p.st[0].node, own, &direct, &bad);
        double largest;
        const bool usable = pe_direct_eval_scaled(&s.p, s.p.st[0].node, own, &direct, &bad, &largest);
        TEST_ASSERT_EQUAL_INT_MESSAGE(usable || !isfinite(f), pe_sym_crosscheck(&s.m, &s.t, in, &bad, &bad), src);
        if (!defined) {
            drop(&s);
            continue;
        }
        for (int k = 0; k < s.m.nparam && isfinite(f) && fabs(f) < 1e6; k++) {
            const char *name = s.m.sym[s.m.param_sym[k]].name;
            const int j = s.m.ninput + k;
            const double exact = at(&s, in, name), x0 = in[j];
            double est[3];
            for (int h = 0; h < 3; h++) {
                const double step = 1e-4 / (1 << h);
                in[j] = x0 + step;
                const double up = at(&s, in, NULL);
                in[j] = x0 - step;
                est[h] = (up - at(&s, in, NULL)) / (2 * step);
            }
            in[j] = x0;
            const double scale = 1 + fabs(est[2]) + fabs(f);
            if (!isfinite(est[0] + est[1] + est[2]) || fabs(est[0] - est[2]) > 1e-6 * scale) continue;
            char msg[8400];
            snprintf(msg, sizeof msg, "model %d by %s: %s", i, name, src);
            TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-5 * scale, est[2], exact, msg);
            compared++;

            /* The displayed derivative is itself a valid expression with the same value. */
            const char *text = s.text[pe_model_find(&s.m, "y")->slot * s.m.nparam + k];
            if (strlen(text) > 4000 || !strcmp(text, "(too long to show)")) continue;
            char again[4100];
            snprintf(again, sizeof again, "z = %s", text);
            PeProgram q;
            PeDiags d;
            pe_diag_clear(&d);
            TEST_ASSERT_TRUE_MESSAGE(pe_parse(again, strlen(again), &q, &d), again);
            double *values = calloc((size_t)q.nname + 1, sizeof *values), v;
            for (int n = 0; n < q.nname; n++)
                if (pe_model_find(&s.m, q.names[n])) values[n] = in[slot(&s, q.names[n])];
            int node;
            if (pe_direct_eval(&q, q.st[0].node, values, &v, &node)) {
                TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-8 * scale, exact, v, again);
                printed++;
            }
            free(values);
            pe_program_free(&q);
        }
        drop(&s);
    }
    TEST_ASSERT_GREATER_THAN_INT(600, compared);
    TEST_ASSERT_GREATER_THAN_INT(500, printed);
}

static void test_sym_crosscheck_finds_a_wrong_tape(void) {
    int node;
    Sym s;
    compile(&s, "y = a*x + 3");
    double in[2] = {2, 5};
    int bad = -1;
    TEST_ASSERT_TRUE(pe_sym_crosscheck(&s.m, &s.t, in, &bad, &node));
    for (int i = 0; i < s.t.nconst; i++)
        if (s.t.consts[i] == 3) s.t.consts[i] = 3.001;
    TEST_ASSERT_FALSE(pe_sym_crosscheck(&s.m, &s.t, in, &bad, &node));
    TEST_ASSERT_EQUAL_INT(0, bad);
    drop(&s);
}

static void test_sym_crosscheck_finds_a_changed_domain(void) {
    int node;
    /* Simplifies to a*x, but the user's sqrt is undefined for negative x. */
    Sym s;
    compile(&s, "y = a*sqrt(x)^2");
    double in[2] = {4, 5};
    int bad = -1;
    TEST_ASSERT_TRUE(pe_sym_crosscheck(&s.m, &s.t, in, &bad, &node));
    in[slot(&s, "x")] = -4;
    in[slot(&s, "a")] = 5;
    TEST_ASSERT_FALSE(pe_sym_crosscheck(&s.m, &s.t, in, &bad, &node));
    drop(&s);
    /* Undefined in both is a plain domain problem, left to prediction. */
    compile(&s, "y = a*log(x)");
    in[slot(&s, "x")] = -4;
    in[slot(&s, "a")] = 5;
    TEST_ASSERT_TRUE(pe_sym_crosscheck(&s.m, &s.t, in, &bad, &node));
    drop(&s);
}

void suite_sym(void) {
    RUN_TEST(test_sym_crosscheck_finds_a_changed_domain);
    RUN_TEST(test_sym_known_derivatives);
    RUN_TEST(test_sym_chain_through_subequations);
    RUN_TEST(test_sym_zero_base_power);
    RUN_TEST(test_sym_branches);
    RUN_TEST(test_sym_no_exceptions_escape);
    RUN_TEST(test_sym_refuses_explosive_models);
    RUN_TEST(test_sym_random_models);
    RUN_TEST(test_sym_crosscheck_finds_a_wrong_tape);
}
