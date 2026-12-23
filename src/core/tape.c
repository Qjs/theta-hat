#include "core/tape.h"
#include "q_util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

int pe_tape_nreg(const PeTape *t) { return t->nin + t->nconst + t->nins; }

bool pe_tape_validate(const PeTape *t) {
    enum { LIMIT = 1 << 24 };
    if (t->nin < 0 || t->nconst < 0 || t->nins < 0 || t->nout < 0) return false;
    if (t->nin > LIMIT || t->nconst > LIMIT || t->nins > LIMIT || t->nout > LIMIT) return false;
    const int first = t->nin + t->nconst;
    for (int i = 0; i < t->nins; i++) {
        const PeIns *n = &t->ins[i];
        if (n->op >= PE_T_COUNT) return false;
        if (n->a < 0 || n->b < 0 || n->c < 0) return false;
        if (n->a >= first + i || n->b >= first + i || n->c >= first + i) return false;
    }
    for (int i = 0; i < t->nout; i++)
        if (t->out[i] < 0 || t->out[i] >= first + t->nins) return false;
    return true;
}

bool pe_tape_eval(const PeTape *t, const f64 *in, f64 *out, f64 *reg) {
    memcpy(reg, in, (size_t)t->nin * sizeof *reg);
    if (t->nconst) memcpy(reg + t->nin, t->consts, (size_t)t->nconst * sizeof *reg);
    f64 *r = reg + t->nin + t->nconst;
    for (int i = 0; i < t->nins; i++) {
        const PeIns *n = &t->ins[i];
        const f64 a = reg[n->a], b = reg[n->b];
        switch ((PeTapeOp)n->op) {
        case PE_T_ADD: r[i] = a + b; break;
        case PE_T_SUB: r[i] = a - b; break;
        case PE_T_MUL: r[i] = a * b; break;
        case PE_T_DIV: r[i] = a / b; break;
        case PE_T_POW: r[i] = pow(a, b); break;
        case PE_T_POWLOG: r[i] = a == 0 && b > 0 ? 0 : pow(a, b) * log(a); break;
        case PE_T_SQRT: r[i] = sqrt(a); break;
        case PE_T_EXP: r[i] = exp(a); break;
        case PE_T_LOG: r[i] = log(a); break;
        case PE_T_SIN: r[i] = sin(a); break;
        case PE_T_COS: r[i] = cos(a); break;
        case PE_T_TAN: r[i] = tan(a); break;
        case PE_T_TANH: r[i] = tanh(a); break;
        case PE_T_LT: r[i] = a < b; break;
        case PE_T_LE: r[i] = a <= b; break;
        case PE_T_SELECT: r[i] = a != 0 ? b : reg[n->c]; break;
        case PE_T_COUNT: return false;
        }
    }
    bool finite = true;
    for (int i = 0; i < t->nout; i++) {
        out[i] = reg[t->out[i]];
        if (!isfinite(out[i])) finite = false;
    }
    return finite;
}

void pe_tape_free(PeTape *t) {
    free(t->consts);
    free(t->ins);
    free(t->out);
    memset(t, 0, sizeof *t);
}
