#pragma once

#include "core/stats.h"
#include "q_util.h"

/* What is drawn again to make a new data set. */
typedef enum {
    PE_BOOT_RESIDUAL, /* scatter around the fitted curve: independent errors, equal after weighting */
    PE_BOOT_ROW,      /* whole rows: independent rows; within each run when parameters differ by run */
    PE_BOOT_RUN,      /* whole runs: rows within a run may be related */
    PE_BOOT_FITTED    /* new measurements from the fitted distribution: it must be the right one */
} PeBootMethod;

enum { PE_BOOT_DEFAULT = 2000, PE_BOOT_LEAST = 100, PE_BOOT_MOST = 20000 };

typedef struct {
    PeBootMethod method;
    int refits; /* 0 means PE_BOOT_DEFAULT */
    u64 seed;   /* the same seed gives the same result everywhere */
} PeBootOptions;

/* All arrays are by free parameter. A parameter with count 0 has no value here: drawing whole runs
 * says nothing about the scatter inside one run. */
typedef struct {
    PeBootMethod method;
    u64 seed;
    int refits, done, failed, nfree;
    int *count;             /* refits that gave a value */
    f64 *values;            /* nfree x refits; the first count of each row, in rising order at the end */
    f64 *se, *bias, *lo, *hi; /* bias: mean of the refits minus the estimate */
} PeBootResult;

typedef struct PeBoot PeBoot;

/* What p points to must outlive the bootstrap; everything else is copied. Needs a fit with sound intervals.
 * NULL with a message when this data cannot be drawn from in that way. */
PeBoot *pe_boot_begin(const PeProblem *p, const f64 *free, const f64 *lo, const f64 *hi, const PeStats *s,
                      const PeBootOptions *o, PeDiags *d);
/* Take up to this many solver steps. True when every refit has ended. */
bool pe_boot_step(PeBoot *b, int steps);

/* Helpers can do refits too, in any order: the result is the same to the last bit. Claim up to most
 * refits that nobody has yet; returns how many, from *from on, or 0 when none are left. */
int pe_boot_claim(PeBoot *b, int most, int *from);
/* What pe_job_run gave for claimed refits, len values in all. False, changing nothing, when it does not fit. */
bool pe_boot_put(PeBoot *b, int from, int n, const f64 *results, size_t len);
/* The helpers are gone: what they had claimed is free again. */
void pe_boot_unclaim(PeBoot *b);
/* One refit in full, whatever its number, without keeping it. set gets nfree values. False when it failed. */
bool pe_boot_refit(PeBoot *b, int refit, f64 *set);
/* After the end: standard errors, bias and intervals at a level. Warnings say when not to rely on
 * them. False, with a message, when too few refits succeeded; se is then NaN. */
bool pe_boot_summarise(PeBoot *b, f64 level, PeDiags *warnings);
const PeBootResult *pe_boot_result(const PeBoot *b);

/* After a summary that succeeded: limits for equation eq at one point, from the same refits. in holds a
 * value for every input. ci is for the curve itself. pi is for one new measurement of weight 1 in this
 * run, and NaN where the equation is not measured. Each refit keeps one drawn error for every point, so
 * limits along a curve are smooth. work needs pe_boot_limits_work doubles. False, with NaN in both, when
 * any refit has no value there, when the curve must be above 0 there and is not, or when whole runs were drawn and the equation differs by run. */
size_t pe_boot_limits_work(const PeBoot *b);
bool pe_boot_limits(const PeBoot *b, int eq, int run, const f64 *in, f64 level, f64 ci[2], f64 pi[2], f64 *work);
void pe_boot_free(PeBoot *b);
