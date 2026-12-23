#ifndef PE_FIT_H
#define PE_FIT_H

#include "core/bind.h"
#include "core/tape.h"

#include <stddef.h>
#include <stdint.h>

/* A compiled model with its data. Borrows all three. The free vector holds the shared parameters
 * in slot order, then each per-run parameter for run 0, 1, ... */
typedef struct {
    const PeModel *m;
    const PeTape *t;
    const PeDataset *s;
} PeProblem;

int pe_problem_nfree(const PeProblem *p);
int pe_problem_free_index(const PeProblem *p, int slot, int run);
int pe_problem_slot(const PeProblem *p, int i, int *run); /* run is -1 for a shared parameter */
void pe_problem_free_name(const PeProblem *p, int i, char *buf, size_t cap); /* "k" or "A [run1]" */

/* Predictions for every measured value, and optionally the nobs x nfree Jacobian. work needs
 * pe_predict_work doubles. Returns false when a value or needed derivative is not finite;
 * bad_obs is then the first such measurement. */
size_t pe_predict_work(const PeProblem *p);
bool pe_predict(const PeProblem *p, const double *free, double *yhat, double *jac, double *work, int *bad_obs);

/* Singular values and vectors of the weighted Jacobian with columns scaled to length 1. norm gets
 * the original lengths, 0 for a parameter with no effect. Overwrites jac. Returns the rank. */
int pe_scaled_svd(const PeProblem *p, const double *free, double *jac, double *norm, double *s, double *V);

typedef enum {
    PE_FIT_RUNNING, PE_FIT_CONVERGED, PE_FIT_MAX_ITER, PE_FIT_NO_PROGRESS, PE_FIT_DOMAIN, PE_FIT_RANK_DEFICIENT,
    PE_FIT_CANCELLED
} PeFitStatus;

typedef struct {
    int max_iter; /* trial steps per start; 0 means 200 */
    int starts;   /* 0 or 1: only the given start */
    uint64_t seed;
} PeFitOptions;

typedef struct PeFit PeFit;

/* Weighted least squares within bounds. lo and hi may be NULL or hold infinities. Refuses bad
 * starts with a message and returns NULL. */
PeFit *pe_fit_begin(const PeProblem *p, const double *start, const double *lo, const double *hi, const PeFitOptions *o,
                    PeDiags *d);
PeFitStatus pe_fit_step(PeFit *f, int iterations);
void pe_fit_cancel(PeFit *f);
PeFitStatus pe_fit_status(const PeFit *f);
const double *pe_fit_params(const PeFit *f); /* best point so far */
double pe_fit_sse(const PeFit *f);           /* weighted */
int pe_fit_iterations(const PeFit *f);
int pe_fit_bad_obs(const PeFit *f);          /* measurement that failed, after PE_FIT_DOMAIN */
void pe_fit_free(PeFit *f);

#endif
