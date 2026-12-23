#include "core/likelihood.h"
#include "core/rng.h"

#include <float.h>
#include <math.h>

#define PI 3.14159265358979323846

const char *pe_objective_name(PeObjective o) {
    static const char *const names[] = {"least_squares", "normal", "lognormal", "gamma"};
    return names[o];
}

/* ---- special functions ------------------------------------------------------------ */

static const f64 ENOUGH = 15; /* from here on the asymptotic series are exact to rounding */

f64 pe_log_minus_digamma(f64 x) {
    if (!(x > 0)) return NAN;
    f64 add = 0, z = x;
    for (; z < ENOUGH; z++) add += 1 / z;
    if (z > x) add += log(x / z);
    const f64 q = 1 / (z * z);
    return add + 0.5 / z +
           q * (1.0 / 12 - q * (1.0 / 120 - q * (1.0 / 252 - q * (1.0 / 240 - q * (1.0 / 132 - q * (691.0 / 32760 - q / 12))))));
}

f64 pe_trigamma(f64 x) {
    if (!(x > 0)) return NAN;
    f64 add = 0, z = x;
    for (; z < ENOUGH; z++) add += 1 / (z * z);
    const f64 q = 1 / (z * z);
    return add + 1 / z + q / 2 +
           q / z * (1.0 / 6 - q * (1.0 / 30 - q * (1.0 / 42 - q * (1.0 / 30 - q * (5.0 / 66 - q * (691.0 / 2730 - q * 7 / 6))))));
}

/* u - log(1 + u), which for small u would lose its digits. */
static f64 above_log(f64 u) {
    if (fabs(u) > 0.01) return u - log1p(u);
    f64 sum = 0;
    for (int k = 11; k >= 2; k--) sum = 1.0 / k - u * sum;
    return u * u * sum;
}

/* What Stirling's formula misses: log(gamma(a)) - (a - 1/2)*log(a) + a - log(2*pi)/2. */
static f64 stirling(f64 a) {
    if (a < ENOUGH) return lgamma(a) - (a - 0.5) * log(a) + a - 0.5 * log(2 * PI);
    const f64 q = 1 / (a * a);
    return (1.0 / 12 - q * (1.0 / 360 - q * (1.0 / 1260 - q * (1.0 / 1680 - q / 1188)))) / a;
}

/* x^a * exp(-x) / gamma(a + 1) */
static f64 gamma_front(f64 x, f64 a) {
    if (a < ENOUGH) return exp(a * log(x) - x - lgamma(a + 1));
    return exp(-a * above_log((x - a) / a) - stirling(a)) / sqrt(2 * PI * a);
}

static const f64 HUGE_SHAPE = 1e8; /* there the normal is the same to four digits or better */

f64 pe_gamma_below(f64 x, f64 a) {
    if (!(a > 0) || isnan(x)) return NAN;
    if (x <= 0) return 0;
    if (a > HUGE_SHAPE) return 0.5 * erfc((a - x) / sqrt(2 * a));
    const f64 front = gamma_front(x, a);
    if (x < a + 1) {
        f64 term = 1, sum = 1;
        for (int k = 1; k < 1000000 && term > DBL_EPSILON * sum / 4; k++) sum += term *= x / (a + k);
        return fmin(front * sum, 1);
    }
    const f64 tiny = 1e-300; /* continued fraction for the other tail (modified Lentz) */
    f64 b = x + 1 - a, c = 1 / tiny, d = 1 / b, h = d;
    for (int k = 1; k < 1000000; k++) {
        const f64 an = -k * (k - a);
        b += 2;
        d = an * d + b;
        d = 1 / (fabs(d) < tiny ? tiny : d);
        c = b + an / c;
        if (fabs(c) < tiny) c = tiny;
        h *= d * c;
        if (fabs(d * c - 1) < 4 * DBL_EPSILON) break;
    }
    return fmax(0, 1 - front * a * h);
}

f64 pe_gamma_quantile(f64 p, f64 a) {
    if (!(p > 0 && p < 1 && a > 0)) return NAN;
    /* In the logarithm of x. This lower limit follows from exp(-x) < 1. */
    f64 lo = (log(p) + lgamma(a + 1)) / a, hi = fmax(log(a) + 1, 1);
    while (pe_gamma_below(exp(hi), a) < p) lo = hi, hi += 1;
    f64 at = CLAMP(log(a), lo, hi);
    for (int i = 0; i < 200 && hi - lo > 2 * DBL_EPSILON * fmax(1, fabs(hi)); i++) { /* Newton, kept inside the bracket */
        const f64 x = exp(at), miss = pe_gamma_below(x, a) - p;
        if (miss == 0) break;
        if (miss > 0) hi = at;
        else lo = at;
        const f64 next = at - miss / (a * gamma_front(x, a));
        if (fabs(next - at) < DBL_EPSILON) break; /* before halving, which could jump away */
        at = next > lo && next < hi ? next : lo + (hi - lo) / 2;
    }
    return exp(at);
}

/* ---- the distributions ------------------------------------------------------------- */

f64 pe_lik_residual(PeObjective o, f64 y, f64 m, f64 *slope) {
    if (!pe_objective_relative(o)) {
        if (slope) *slope = 1;
        return y - m;
    }
    if (slope) *slope = NAN;
    if (!(m > 0 && y > 0) || !isfinite(m)) return NAN;
    if (slope) *slope = 1 / m;
    if (o == PE_LOGNORMAL) return log(y / m);
    /* Half the deviance of the gamma, y/m - 1 - log(y/m), is what its likelihood depends on. */
    const f64 u = (y - m) / m;
    if (u == 0) return 0;
    const f64 r = copysign(sqrt(2 * (u < -0.5 ? u - log(y / m) : above_log(u))), u);
    if (slope) *slope = u / (m * r);
    return r;
}

f64 pe_lik_scatter(PeObjective o, f64 q) {
    if (!(q >= 0)) return NAN;
    if (o != PE_GAMMA) return sqrt(q);
    if (q == 0) return INFINITY;
    /* The shape k solves log(k) - digamma(k) = q/2. */
    const f64 h = q / 2;
    f64 k = (3 - h + sqrt((h - 3) * (h - 3) + 24 * h)) / (12 * h);
    for (int i = 0; i < 100; i++) {
        const f64 slope = k > 1e4 ? -1 / (2 * k) - 1 / (6 * k * k) : 1 - k * pe_trigamma(k);
        const f64 step = CLAMP((pe_log_minus_digamma(k) - h) / slope, -1.0, 1.0);
        k *= exp(-step);
        if (fabs(step) < 4 * DBL_EPSILON) break;
    }
    return k;
}

f64 pe_lik_log(PeObjective o, f64 sum, const f64 *y, const f64 *w, int n) {
    if (!(sum > 0) || n < 1) return NAN;
    f64 logs = 0;
    for (int i = 0; i < n; i++) logs += pe_objective_relative(o) ? -log(y[i]) : log(w[i]) / 2;
    const f64 s = pe_lik_scatter(o, sum / n);
    if (o == PE_GAMMA) return logs + n * (0.5 * log(s / (2 * PI)) - stirling(s)) - s * sum / 2;
    return logs - n * (log(s * sqrt(2 * PI)) + 0.5);
}

f64 pe_aicc(f64 loglik, int k, int n) { return n > k + 1 ? 2 * k - 2 * loglik + 2.0 * k * (k + 1) / (n - k - 1) : NAN; }

f64 pe_lik_density(PeObjective o, f64 y, f64 m, f64 s) {
    if (pe_objective_relative(o) && !(y > 0 && m > 0)) return 0;
    if (o == PE_GAMMA) return gamma_front(s * y / m, s) * s / y;
    const f64 z = (o == PE_LOGNORMAL ? log(y / m) : y - m) / s;
    return exp(-z * z / 2) / (s * sqrt(2 * PI)) / (o == PE_LOGNORMAL ? y : 1);
}

f64 pe_lik_below(PeObjective o, f64 y, f64 m, f64 s) {
    if (pe_objective_relative(o) && !(y > 0)) return 0;
    if (o == PE_GAMMA) return pe_gamma_below(s * y / m, s);
    return 0.5 * erfc(-(o == PE_LOGNORMAL ? log(y / m) : y - m) / (s * sqrt(2)));
}

f64 pe_lik_quantile(PeObjective o, f64 p, f64 m, f64 s) {
    if (!(p > 0 && p < 1)) return NAN;
    if (o == PE_GAMMA) return m / s * pe_gamma_quantile(p, s);
    /* The square of a standard normal is a chi-square with one degree of freedom. */
    const f64 z = p == 0.5 ? 0 : copysign(sqrt(2 * pe_gamma_quantile(fabs(2 * p - 1), 0.5)), p - 0.5);
    return o == PE_LOGNORMAL ? m * exp(z * s) : m + z * s;
}

static f64 draw_normal(u64 *random) {
    const f64 u = 1 - pe_random_unit(random), v = pe_random_unit(random);
    return sqrt(-2 * log(u)) * cos(2 * PI * v);
}

f64 pe_lik_draw(PeObjective o, f64 m, f64 s, u64 *random) {
    if (o == PE_LOGNORMAL) return m * exp(s * draw_normal(random));
    if (o != PE_GAMMA) return m + s * draw_normal(random);
    /* Marsaglia and Tsang (2000). It accepts more than 95% of the time. */
    const f64 a = s < 1 ? s + 1 : s, d = a - 1.0 / 3, c = 1 / sqrt(9 * d);
    const f64 less = s < 1 ? pow(1 - pe_random_unit(random), 1 / s) : 1;
    for (;;) {
        const f64 z = draw_normal(random), t = 1 + c * z, v = t * t * t;
        if (t <= 0) continue;
        if (log(1 - pe_random_unit(random)) < z * z / 2 + d - d * v + d * log(v)) return m / s * d * v * less;
    }
}
