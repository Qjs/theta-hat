#pragma once

#include "core/lang.h"
#include "q_util.h"

/* How measurements scatter around the predicted value m > 0 or, for the normal, any m.
 *   normal     standard deviation s, or s/sqrt(w) for a measurement of weight w
 *   lognormal  log(y) is normal around log(m) with standard deviation s, so m is the median
 *   gamma      mean m and shape k: the standard deviation is m/sqrt(k)
 * Least squares is the normal. Here s or k is called the scatter.
 *
 * For each of them the likelihood is greatest where a sum of squared residuals is least, whatever
 * the scatter. The scatter then follows from that sum. */

const char *pe_objective_name(PeObjective o); /* as typed: "least_squares", "gamma" */
/* True when the scatter grows with the prediction. Such data and predictions must be above 0. */
static inline bool pe_objective_relative(PeObjective o) { return o == PE_LOGNORMAL || o == PE_GAMMA; }

/* The residual to square and add up, for weight 1. slope gets minus its derivative by m. NaN when
 * the distribution allows no such y or m. */
f64 pe_lik_residual(PeObjective o, f64 y, f64 m, f64 *slope);

/* The scatter with the greatest likelihood, given the mean of the squared residuals. */
f64 pe_lik_scatter(PeObjective o, f64 mean_square);
/* The greatest log-likelihood. n measurements y with weights w; w matters to the normal only. */
f64 pe_lik_log(PeObjective o, f64 sum_of_squares, const f64 *y, const f64 *w, int n);
/* Akaike's criterion corrected for few data; smaller is better. k counts the scatter too. NaN
 * unless n > k + 1. */
f64 pe_aicc(f64 loglik, int k, int n);

f64 pe_lik_density(PeObjective o, f64 y, f64 m, f64 scatter);
f64 pe_lik_below(PeObjective o, f64 y, f64 m, f64 scatter); /* the probability of a value below y */
f64 pe_lik_quantile(PeObjective o, f64 p, f64 m, f64 scatter);
f64 pe_lik_draw(PeObjective o, f64 m, f64 scatter, u64 *random);

/* Quantile of the gamma distribution with this shape and scale 1; twice that at df/2 is the
 * quantile of chi-square. NaN unless 0 < p < 1 and shape > 0. */
f64 pe_gamma_quantile(f64 p, f64 shape);
f64 pe_gamma_below(f64 x, f64 shape); /* its cumulative probability */
f64 pe_log_minus_digamma(f64 x);      /* log(x) - digamma(x), precise for large x */
f64 pe_trigamma(f64 x);
