#include "helpers.h"
#include "q_util.h"
#include "unity.h"
#include <stdio.h>
#include <string.h>

/* The published models, typed in the app's own language. */
const struct NistModel NIST[10] = {
    {"Misra1a", "y = b1*(1-exp(-b2*x))", 0},
    {"DanWood", "y = b1*x^b2", 0},
    {"Kirby2", "y = (b1 + b2*x + b3*x^2)/(1 + b4*x + b5*x^2)", 0},
    {"ENSO", "y = b1 + b2*cos(2*pi*x/12) + b3*sin(2*pi*x/12) + b5*cos(2*pi*x/b4) + b6*sin(2*pi*x/b4) "
             "+ b8*cos(2*pi*x/b7) + b9*sin(2*pi*x/b7)\nfixed pi = 3.141592653589793238462643383279", 0},
    {"Hahn1", "y = (b1+b2*x+b3*x^2+b4*x^3)/(1+b5*x+b6*x^2+b7*x^3)", 1},
    {"Rat42", "y = b1/(1+exp(b2-b3*x))", 1},
    {"Thurber", "y = (b1+b2*x+b3*x^2+b4*x^3)/(1+b5*x+b6*x^2+b7*x^3)", 1},
    {"MGH09", "y = b1*(x^2+x*b2)/(x^2+x*b3+b4)", 1},
    {"BoxBOD", "y = b1*(1-exp(-b2*x))", 1},
    {"Eckerle4", "y = (b1/b2)*exp(-0.5*((x-b3)/b2)^2)", 1},
};

void nist_read(const char *name, Nist *o) {
    char path[400], line[300];
    memset(o, 0, sizeof *o);
    snprintf(path, sizeof path, "%s/nist/%s.dat", PE_TEST_DATA, name);
    FILE *f = fopen(path, "r");
    TEST_ASSERT_NOT_NULL_MESSAGE(f, path);
    int data = 0;
    size_t len = (size_t)sprintf(o->csv, "y,x\n");
    while (fgets(line, sizeof line, f)) {
        int k;
        f64 v[4], x, y;
        if (sscanf(line, " b%d = %lf %lf %lf %lf", &k, &v[0], &v[1], &v[2], &v[3]) == 5) {
            o->start[0][k - 1] = v[0];
            o->start[1][k - 1] = v[1];
            o->value[k - 1] = v[2];
            o->sd[k - 1] = v[3];
            o->np = k;
        }
        const char *sse = strstr(line, "Residual Sum of Squares:");
        if (sse) sscanf(sse + 24, "%lf", &o->sse);
        const char *y_at = strstr(line, "Data:"), *x_at = strstr(line, " x");
        if (y_at && x_at && strstr(line, " y ")) data = 1;
        else if (data && sscanf(line, "%lf %lf", &y, &x) == 2) {
            len += (size_t)sprintf(o->csv + len, "%.17g,%.17g\n", y, x);
            o->n++;
        }
    }
    fclose(f);
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, o->np, name);
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(o->np, o->n, name);
}

PeFit *nist_fit(Case *c, const Nist *n, int start, PeFitStatus *status) {
    f64 s[9];
    for (int k = 0; k < n->np; k++) {
        char b[4];
        snprintf(b, sizeof b, "b%d", k + 1);
        s[case_index(c, b, 0)] = n->start[start][k];
    }
    PeDiags d;
    pe_diag_clear(&d);
    PeFit *f = pe_fit_begin(&c->p, s, NULL, NULL, NULL, &d);
    TEST_ASSERT_NOT_NULL(f);
    *status = pe_fit_step(f, 1000000);
    return f;
}
