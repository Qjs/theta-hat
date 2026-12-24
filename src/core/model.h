#pragma once

#include "core/lang.h"
#include "q_util.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { PE_MAX_INPUTS = 32, PE_MAX_PARAMS = 64, PE_MAX_EQUATIONS = 64 };

typedef enum { PE_INPUT, PE_PARAM, PE_PARAM_RUN, PE_FIXED, PE_EQUATION } PeRole;

typedef struct {
    char name[PE_NAME_CAP];
    PeRole role;
    int column;     /* matching data column, or -1 */
    int slot;       /* input index, parameter index, or equation index in dependency order; -1 for fixed */
    int node;       /* equations: expression */
    f64 fixed;
    bool is_output; /* an equation compared with a measured column */
    int line, col;  /* where it is defined or first used */
} PeSymbol;

/* What each name in a program means for a given set of columns. Keeps a pointer to the program,
 * which must outlive it. Shared and per-run parameters share one list of slots. */
typedef struct {
    const PeProgram *prog;
    PeSymbol *sym;
    int nsym, ninput, nparam, neq, noutput;
    PeObjective objective;
    int weight_column;                 /* -1 when there is none */
    bool by_column;                    /* the fit weights each measured column by its own scatter */
    int *by_name;                      /* symbol for each program name, -1 when it has none */
    int input_sym[PE_MAX_INPUTS];
    int param_sym[PE_MAX_PARAMS];
    int eq_sym[PE_MAX_EQUATIONS];      /* dependencies first */
} PeModel;

/* ncols may be 0 to check a model before any data is loaded. Hints are not errors. */
bool pe_model_build(const PeProgram *p, const char *const *cols, int ncols, PeModel *out, PeDiags *errors, PeDiags *hints);
void pe_model_free(PeModel *m);
const PeSymbol *pe_model_find(const PeModel *m, const char *name);
static inline const char *pe_equation_name(const PeModel *m, int eq) { return m->sym[m->eq_sym[eq]].name; }
static inline bool pe_equation_measured(const PeModel *m, int eq) { return m->sym[m->eq_sym[eq]].is_output; }
static inline const char *pe_input_name(const PeModel *m, int k) { return m->sym[m->input_sym[k]].name; }

#ifdef __cplusplus
}
#endif
