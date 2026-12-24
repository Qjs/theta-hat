#pragma once

#include "core/bootstrap.h"

/* The refits of a bootstrap as a block of bytes, for a helper with a memory of its own, such as a web
 * worker. It holds the tape and the numbers, no text. The bytes are only for a helper built from the
 * same sources for the same kind of processor; everything in them is checked before use. */

/* x, lo, hi, s and o as for pe_boot_begin. Caller frees. NULL without memory. */
u8 *pe_job_write(const PeProblem *p, const f64 *x, const f64 *lo, const f64 *hi, const PeStats *s, const PeBootOptions *o, size_t *len);

typedef struct PeJob PeJob;
/* NULL when the bytes are damaged or there is no memory. Keeps nothing of bytes. */
PeJob *pe_job_read(const u8 *bytes, size_t len);
/* Values in the answer for each refit: 1 or 0 for whether it succeeded, then the parameters. */
int pe_job_stride(const PeJob *j);
/* Refits from, from + 1, ... in full. out needs n x stride values, and is what pe_boot_put takes. */
void pe_job_run(PeJob *j, int from, int n, f64 *out);
void pe_job_free(PeJob *j);
