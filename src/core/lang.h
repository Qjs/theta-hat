#pragma once

#include "core/diag.h"
#include "q_util.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { PE_MAX_SOURCE = 65536, PE_MAX_NODES = 4096, PE_MAX_DEPTH = 128, PE_NAME_CAP = 64 };

typedef enum {
    PE_NUM, PE_NAME, PE_NEG, PE_ADD, PE_SUB, PE_MUL, PE_DIV, PE_POW,
    PE_EXP, PE_LOG, PE_LOG10, PE_SQRT, PE_SIN, PE_COS, PE_TAN, PE_TANH,
    PE_ABS, PE_MIN, PE_MAX, PE_IF, PE_LT, PE_LE, PE_GT, PE_GE
} PeOp;

/* Children always have lower indices than their parent, and a subtree is contiguous. */
typedef struct {
    PeOp op;
    int a, b, c; /* children, -1 when absent */
    f64 num;     /* PE_NUM */
    int name;    /* PE_NAME */
    int line, col, len;
} PeNode;

typedef enum { PE_LEAST_SQUARES, PE_NORMAL, PE_LOGNORMAL, PE_GAMMA } PeObjective;
/* Is this the name of an objective, such as gamma? Not reserved: these may also name a parameter. */
bool pe_objective_known(const char *word);
typedef enum { PE_ST_EQUATION, PE_ST_FIXED, PE_ST_PER_RUN, PE_ST_OBJECTIVE } PeStatementKind;

typedef struct {
    PeStatementKind kind;
    int name;        /* -1 for the objective */
    int node;        /* -1 when there is no expression */
    int weight_name; /* objective only, -1 when there is no column of weights */
    bool by_column;  /* objective only: weight each measured column by its own scatter */
    PeObjective objective;
    int line, col, len;
} PeStatement;

typedef struct {
    PeNode *nodes;
    int nnode;
    PeStatement *st;
    int nst;
    char (*names)[PE_NAME_CAP];
    int nname;
} PeProgram;

/* Parse a model. Every faulty line adds a message. The program is valid only when this returns
 * true; free it either way. */
bool pe_parse(const char *src, size_t len, PeProgram *out, PeDiags *d);
void pe_program_free(PeProgram *p);

/* Evaluate the user's own tree. name_values is indexed by name. Returns false and the node that
 * failed when a needed operation has no finite result. */
bool pe_direct_eval(const PeProgram *p, int node, const f64 *name_values, f64 *out, int *bad_node);
/* The same, also reporting the largest finite magnitude met on the way, to judge rounding error.
 * Values too large to store count as infinity here, as they do in the tape: 1/(1 + exp(800)) is 0. */
bool pe_direct_eval_scaled(const PeProgram *p, int node, const f64 *name_values, f64 *out, int *bad_node,
                           f64 *largest);

/* First node of a node's contiguous subtree. */
int pe_subtree_first(const PeProgram *p, int node);

/* A letter, then letters, digits or underscores; shorter than 64 bytes; not a reserved word. */
bool pe_name_valid(const char *s);
bool pe_word_reserved(const char *s);

int pe_function_count(void);
const char *pe_function_name(int i);

#ifdef __cplusplus
}
#endif
