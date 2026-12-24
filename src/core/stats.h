#pragma once

#include "core/fit.h"
#include "q_util.h"

/* Quantile of Student's t. NaN unless 0 < p < 1 and df > 0. */
f64 pe_t_quantile(f64 p, f64 df);

/* How well the data determine a fitted model, from its linearization at the estimates. */
typedef struct {
    int nfree, nobs, rank;
    f64 df;   /* nobs - rank */
    f64 s2;   /* residual variance for weight 1; NaN when df is 0 */
    f64 cond; /* of the scaled Jacobian; infinite when rank < nfree */
    /* By free parameter; NULL when intervals_ok is false. cov and corr are nfree x nfree. */
    f64 *se, *lo, *hi, *cov, *corr;
    /* Log-likelihood at the estimates, and AICc from it, counting the scatter as a parameter, or that of each column. NaN when
     * the curve goes through every measurement or there are too few of them. */
    f64 loglik, aicc;
    int nlik; /* parameters counted */
    f64 scatter, scatter_se, scatter_lo, scatter_hi; /* see core/likelihood.h; NaN without intervals */
    bool intervals_ok;
    char why_not[320];
} PeStats;

/* free: fitted parameters; lo and hi: their bounds, or NULL; level: such as 0.95. Warnings name
 * parameters the data cannot determine, or only weakly, with the input at fault where one stands out,
 * and a measured column that least squares nearly ignores. Returns false, with a message, only
 * when nothing could be computed. */
bool pe_stats_build(const PeProblem *p, const f64 *free, const f64 *lo, const f64 *hi, f64 sse, f64 level, PeStats *out, PeDiags *warnings);
void pe_stats_free(PeStats *s);
/* The weight of a measurement of equation eq when weights go by column, otherwise 1. */
f64 pe_column_weight(const PeProblem *p, int eq);
/* The residual standard deviation of a measured column in its own units; with a column of weights, for weight 1. */
f64 pe_column_sd(const PeProblem *p, const PeStats *s, int eq);
/* The same warnings about parameters and inputs, for the values an unsettled fit stopped at. */
void pe_stats_doubt(const PeProblem *p, const f64 *free, f64 sse, f64 level, PeDiags *warnings);

/* A curve of equation eq over one input, for one run. held gives every input's value; the entry
 * for the moving input is ignored. */
typedef struct {
    int eq, input, run;
    const f64 *held;
    f64 from, to;
    int n;
} PeBandRequest;

/* x and y have n entries. ci and pi get the lower and upper limit for each at the given level, so 2n
 * entries: ci for the curve itself, pi for one new measurement of this equation in this run, of weight 1 if the data have weights, only where the equation is measured. sens is
 * n x nfree and holds parameter * dy/dparameter. Any output may be NULL. Values that do not exist
 * are NaN. s may be NULL when ci and pi are. Returns false for a bad request or no memory. */
bool pe_band(const PeProblem *p, const f64 *free, const PeStats *s, f64 level, const PeBandRequest *r, f64 *x,
             f64 *y, f64 *ci, f64 *pi, f64 *sens);
