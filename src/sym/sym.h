#ifndef PE_SYM_H
#define PE_SYM_H

#include "core/model.h"
#include "core/tape.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Differentiate a model and compile it.
 * Tape inputs:  the model's inputs, then its parameters. Fixed values become constants.
 * Tape outputs: for each equation, its value then its derivative by every parameter, so each
 *               equation has 1 + nparam outputs.
 * deriv_text (optional) receives neq*nparam strings in the model language; free with
 * pe_sym_free_text. No C++ exception leaves these functions. */
bool pe_sym_compile(const PeModel *m, PeTape *tape, char ***deriv_text, PeDiags *d);
void pe_sym_free_text(char **text, int n);

/* Compare the tape's values with the user's own expressions at one point. Fails when they differ,
 * or when simplifying gave a value where the user's expression has none. An equation undefined in
 * both is left for prediction to report. bad_node is the operation that has no value, or -1 when
 * the values differ. */
bool pe_sym_crosscheck(const PeModel *m, const PeTape *t, const double *in, int *bad_eq, int *bad_node);

#ifdef __cplusplus
}
#endif
#endif
