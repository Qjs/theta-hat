/* The module inside a web worker: it takes a job and does refits of it. web/worker.js calls these. */
#include "core/job.h"

#include <emscripten.h>
#include <stdlib.h>

static PeJob *job;
static f64 *results;

/* Replaces the job before it. False when it cannot be read. */
EMSCRIPTEN_KEEPALIVE int pe_worker_job(const u8 *bytes, int len) {
    pe_job_free(job);
    job = pe_job_read(bytes, (size_t)len);
    return job != NULL;
}

EMSCRIPTEN_KEEPALIVE int pe_worker_stride(void) { return job ? pe_job_stride(job) : 0; }

/* n x stride values, valid until the next call. NULL without a job or memory. */
EMSCRIPTEN_KEEPALIVE const f64 *pe_worker_run(int from, int n) {
    free(results);
    results = job && n > 0 ? malloc((size_t)n * (size_t)pe_job_stride(job) * sizeof *results) : NULL;
    if (results) pe_job_run(job, from, n, results);
    return results;
}
