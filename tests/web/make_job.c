/* Writes a job and its results to a file, for worker.test.mjs: the length of the job, the job, and 40 refits. */
#include "core/job.h"
#include "helpers.h"
#include "unity.h"
#include <stdio.h>
#include <stdlib.h>

void setUp(void) {}
void tearDown(void) {}

int main(int argc, char **argv) {
    Case c;
    PeFitStatus status;
    PeStats st;
    PeDiags d;
    size_t len;
    case_open(&c, "y = a*exp(-b*x)", "x,y\n0,4.1\n0.5,3.0\n1,2.5\n1.5,1.8\n2,1.5\n3,0.7\n");
    PeFit *fit = case_fit(&c, &status, "a", 1.0, "b", 0.5, NULL);
    pe_diag_clear(&d);
    if (argc != 2 || !pe_stats_build(&c.p, pe_fit_params(fit), NULL, NULL, pe_fit_sse(fit), 0.95, &st, &d)) return 1;
    u8 *bytes = pe_job_write(&c.p, pe_fit_params(fit), NULL, NULL, &st, &(PeBootOptions){PE_BOOT_RESIDUAL, 100, 9}, &len);
    PeJob *job = bytes ? pe_job_read(bytes, len) : NULL;
    f64 out[40 * 3];
    if (!job || pe_job_stride(job) != 3) return 1;
    pe_job_run(job, 0, 40, out);
    FILE *f = fopen(argv[1], "wb");
    if (!f) return 1;
    const u32 n = (u32)len;
    const bool ok = fwrite(&n, sizeof n, 1, f) == 1 && fwrite(bytes, len, 1, f) == 1 && fwrite(out, sizeof out, 1, f) == 1;
    return fclose(f) || !ok;
}
