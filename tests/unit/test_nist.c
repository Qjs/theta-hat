#include "helpers.h"
#include "suites.h"
#include "unity.h"
#include <math.h>
#include <stdio.h>

static void test_nist_certified_values(void) {
    for (int i = 0; i < 10; i++) {
        Nist n;
        nist_read(NIST[i].name, &n);
        Case c;
        case_open(&c, NIST[i].model, n.csv);
        PeFitStatus st;
        PeFit *f = nist_fit(&c, &n, NIST[i].start, &st);
        char msg[160];
        snprintf(msg, sizeof msg, "%s: status %d after %d steps, sse %.10g", NIST[i].name, st, pe_fit_iterations(f), pe_fit_sse(f));
        TEST_ASSERT_EQUAL_INT_MESSAGE(PE_FIT_CONVERGED, st, msg);
        TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-6 * n.sse, n.sse, pe_fit_sse(f), msg);
        for (int k = 0; k < n.np; k++) {
            char b[4];
            snprintf(b, sizeof b, "b%d", k + 1);
            TEST_ASSERT_DOUBLE_WITHIN_MESSAGE(1e-6 * fabs(n.value[k]), n.value[k], pe_fit_params(f)[case_index(&c, b, 0)], msg);
        }
        pe_fit_free(f);
        case_close(&c);
    }
}

void suite_nist(void) { RUN_TEST(test_nist_certified_values); }
