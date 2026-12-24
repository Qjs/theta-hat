#pragma once

#include "core/stats.h"
#include "q_util.h"

/* Fits of different models to the same measurements, kept side by side and ranked by AICc. */
enum { PE_MOST_COMPARED = 8 };
typedef struct {
    int id; /* 0 to PE_MOST_COMPARED - 1; stays with the fit, so its letter and colour do too */
    char equation[200]; /* the model on one line, without its objective */
    PeObjective objective;
    bool by_column;  /* least squares with weights by column */
    int nlik;        /* parameters counted, with the scatter */
    f64 loglik, aicc, scatter;
    f64 behind;      /* AICc less the lowest one here */
    f64 share;       /* Akaike weight: of the total support, within these fits only */
    f64 *yhat;       /* one prediction for each of the measurements */
    f64 *root;       /* and the square root of its weight */
    char *text;      /* the model without comments and spaces, to know it again */
} PeCompared;

typedef struct {
    PeCompared fit[PE_MOST_COMPARED]; /* the lowest AICc first */
    int n, nobs;
    int *column; /* table column of each measurement */
    int *cell;   /* which cell of the table it is, ascending */
} PeComparison;

/* Add a fit, replacing an earlier one of the same model. Returns its id, or -1 with the reason in
 * why, a full sentence. The comparison owns copies of all it keeps. */
int pe_compare_add(PeComparison *c, const char *model_text, const PeProblem *p, const f64 *free_values, const PeStats *s, char *why,
                   size_t cap);
void pe_compare_remove(PeComparison *c, int i); /* by position */
void pe_compare_clear(PeComparison *c);

/* The density of the measurements in one table column by one fit, averaged over them: what a
 * histogram of that column should look like if the fit is right. */
f64 pe_compare_density(const PeComparison *c, int i, int column, f64 y);
/* The number of measurements in the column that the fit expects from one value to another. */
f64 pe_compare_expected(const PeComparison *c, int i, int column, f64 from, f64 to);
/* Does the fit predict one and the same value for the whole column, as for a plain sample? */
bool pe_compare_is_sample(const PeComparison *c, int i, int column);
