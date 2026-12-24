#pragma once

#include "core/bind.h"
#include "core/tape.h"
#include "q_util.h"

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
bool pe_predict(const PeProblem *p, const f64 *free, f64 *yhat, f64 *jac, f64 *work, int *bad_obs);

/* Singular values and vectors of the weighted Jacobian with columns scaled to length 1. Where the
 * scatter grows with the prediction, each row is divided by its prediction in yhat. norm gets the
 * original lengths, 0 for a parameter with no effect. Overwrites jac. Returns the rank. */
int pe_scaled_svd(const PeProblem *p, const f64 *free, const f64 *yhat, f64 *jac, f64 *norm, f64 *s, f64 *V);

typedef enum {
    PE_FIT_RUNNING, PE_FIT_CONVERGED, PE_FIT_MAX_ITER, PE_FIT_NO_PROGRESS, PE_FIT_DOMAIN, PE_FIT_RANK_DEFICIENT,
    PE_FIT_CANCELLED,
    PE_FIT_NO_SCATTER /* by_column only: the curve passes through every value of a column */
} PeFitStatus;

typedef struct {
    int max_iter; /* trial steps per start; 0 means 200 */
    int starts;   /* 0 or 1: only the given start */
    u64 seed;
} PeFitOptions;

typedef struct PeFit PeFit;

/* When the model says by_column, the weights in the data only count repeated measurements. The fit
 * then finds a variance for each measured column along with the parameters, by greatest likelihood
 * for normal errors, and pe_fit_weights tells the weights that follow. */
/* Weighted least squares within bounds, or the greatest likelihood for the other objectives. lo and hi may be NULL or hold infinities. Refuses bad
 * starts with a message and returns NULL. */
PeFit *pe_fit_begin(const PeProblem *p, const f64 *start, const f64 *lo, const f64 *hi, const PeFitOptions *o,
                    PeDiags *d);
PeFitStatus pe_fit_step(PeFit *f, int iterations);
void pe_fit_cancel(PeFit *f);
PeFitStatus pe_fit_status(const PeFit *f);
const f64 *pe_fit_params(const PeFit *f); /* best point so far */
f64 pe_fit_sse(const PeFit *f);           /* weighted; of the residuals in core/likelihood.h */
/* The weight of each measurement at the best point. out may be the weights of the data themselves. */
void pe_fit_weights(const PeFit *f, f64 *out);
int pe_fit_iterations(const PeFit *f);
int pe_fit_bad_obs(const PeFit *f);          /* measurement that failed, after PE_FIT_DOMAIN; one of the column, after PE_FIT_NO_SCATTER */
void pe_fit_free(PeFit *f);
