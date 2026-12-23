#pragma once

#include "q_util.h"

/* SplitMix64: small, seedable, and the same everywhere. Not for security. */
static inline u64 pe_random(u64 *state) {
    u64 z = (*state += UINT64_C(0x9E3779B97F4A7C15));
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}

/* Uniform in [0, 1). */
static inline f64 pe_random_unit(u64 *state) { return (f64)(pe_random(state) >> 11) * 0x1p-53; }
