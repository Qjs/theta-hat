#ifndef PE_TAPE_H
#define PE_TAPE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PE_T_ADD, PE_T_SUB, PE_T_MUL, PE_T_DIV, PE_T_POW, PE_T_POWLOG, /* POWLOG(b,e) = b^e*log(b), 0 when b = 0 < e */
    PE_T_SQRT, PE_T_EXP, PE_T_LOG, PE_T_SIN, PE_T_COS, PE_T_TAN, PE_T_TANH,
    PE_T_LT, PE_T_LE, PE_T_SELECT, /* SELECT(c,a,b) = c ? a : b */
    PE_T_COUNT
} PeTapeOp;

typedef struct {
    uint8_t op;
    int a, b, c; /* registers; unused operands are 0 */
} PeIns;

/* Straight-line code. Registers are the inputs, then the constants, then one per instruction. */
typedef struct {
    int nin, nconst, nins, nout;
    double *consts;
    PeIns *ins;
    int *out;
} PeTape;

/* True when every operand and output is an earlier, existing register. Check before evaluating
 * a tape that came from anywhere else. */
bool pe_tape_validate(const PeTape *t);
int pe_tape_nreg(const PeTape *t);

/* reg needs pe_tape_nreg doubles. Always fills out; returns false if any output is not finite. */
bool pe_tape_eval(const PeTape *t, const double *in, double *out, double *reg);
void pe_tape_free(PeTape *t);

#ifdef __cplusplus
}
#endif
#endif
