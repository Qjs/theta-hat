#ifndef PE_STATS_H
#define PE_STATS_H

#include "core/fit.h"

/* Quantile of Student's t. NaN unless 0 < p < 1 and df > 0. */
double pe_t_quantile(double p, double df);

/* How well the data determine a fitted model, from its linearization at the estimates. */
typedef struct {
    int nfree, nobs, rank;
    double df;   /* nobs - rank */
    double s2;   /* residual variance for weight 1; NaN when df is 0 */
    double cond; /* of the scaled Jacobian; infinite when rank < nfree */
    /* By free parameter; NULL when intervals_ok is false. cov and corr are nfree x nfree. */
    double *se, *lo, *hi, *cov, *corr;
    bool intervals_ok;
    char why_not[320];
} PeStats;

/* free: fitted parameters; lo and hi: their bounds, or NULL; level: such as 0.95. Warnings name
 * parameters the data cannot determine or barely tell apart. Returns false, with a message, only
 * when nothing could be computed. */
bool pe_stats_build(const PeProblem *p, const double *free, const double *lo, const double *hi, double sse, double level,
                    PeStats *out, PeDiags *warnings);
void pe_stats_free(PeStats *s);

/* A curve of equation eq over one input, for one run. held gives every input's value; the entry
 * for the moving input is ignored. */
typedef struct {
    int eq, input, run;
    const double *held;
    double from, to;
    int n;
} PeBandRequest;

/* x and y have n entries. ci and pi get half-widths at the given level: ci for the curve itself, pi
 * for one new measurement of weight 1 in this run, only where the equation is measured. sens is
 * n x nfree and holds parameter * dy/dparameter. Any output may be NULL. Values that do not exist
 * are NaN. s may be NULL when ci and pi are. Returns false for a bad request or no memory. */
bool pe_band(const PeProblem *p, const double *free, const PeStats *s, double level, const PeBandRequest *r, double *x,
             double *y, double *ci, double *pi, double *sens);

#endif
