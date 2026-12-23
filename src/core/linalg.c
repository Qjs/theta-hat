#include "core/linalg.h"

#include <float.h>
#include <math.h>
#include <string.h>

enum { MAX_N = 64 };

void pe_qr(double *A, int m, int n, double *b, int *perm) {
    double left[MAX_N] = {0}; /* squared length of each column from row k down */
    for (int j = 0; j < n; j++) perm[j] = j;
    for (int i = 0; i < m; i++)
        for (int j = 0; j < n; j++) left[j] += A[i * n + j] * A[i * n + j];
    for (int k = 0; k < n; k++) {
        int p = k;
        for (int j = k + 1; j < n; j++)
            if (left[j] > left[p]) p = j;
        if (p != k) {
            for (int i = 0; i < m; i++) {
                const double t = A[i * n + k];
                A[i * n + k] = A[i * n + p];
                A[i * n + p] = t;
            }
            const int t = perm[k];
            perm[k] = perm[p];
            perm[p] = t;
            left[p] = left[k];
        }
        double len = 0;
        for (int i = k; i < m; i++) len += A[i * n + k] * A[i * n + k];
        len = sqrt(len);
        if (len == 0) return; /* the rest is zero */

        /* Reflect column k onto the diagonal. The reflector v overwrites the column for now. */
        const double head = A[k * n + k], diag = head > 0 ? -len : len;
        const double tau = 1 / (len * (len + fabs(head)));
        A[k * n + k] = head - diag;
        double dot[MAX_N] = {0}, dot_b = 0;
        for (int i = k; i < m; i++) {
            const double v = A[i * n + k];
            for (int j = k + 1; j < n; j++) dot[j] += v * A[i * n + j];
            if (b) dot_b += v * b[i];
        }
        for (int j = k + 1; j < n; j++) left[j] = 0;
        for (int i = k; i < m; i++) {
            const double v = A[i * n + k] * tau;
            for (int j = k + 1; j < n; j++) {
                A[i * n + j] -= v * dot[j];
                if (i > k) left[j] += A[i * n + j] * A[i * n + j];
            }
            if (b) b[i] -= v * dot_b;
            A[i * n + k] = 0;
        }
        A[k * n + k] = diag;
    }
}

bool pe_qr_solve(double *A, int m, int n, double *b, double *x) {
    int perm[MAX_N];
    double y[MAX_N];
    pe_qr(A, m, n, b, perm);
    const double tiny = 4 * m * DBL_EPSILON * fabs(A[0]);
    for (int i = n - 1; i >= 0; i--) {
        const double r = A[i * n + i];
        if (!(fabs(r) > tiny)) return false;
        double t = b[i];
        for (int j = i + 1; j < n; j++) t -= A[i * n + j] * y[j];
        y[i] = t / r;
    }
    for (int i = 0; i < n; i++) x[perm[i]] = y[i];
    return true;
}

void pe_svd(double *A, int m, int n, double *s, double *V) {
    /* A tall matrix has the same singular values and right vectors as its R factor. */
    int perm[MAX_N];
    if (m > n) {
        pe_qr(A, m, n, NULL, perm);
        m = n;
    } else {
        for (int j = 0; j < n; j++) perm[j] = j;
    }
    double W[MAX_N * MAX_N];
    memset(W, 0, sizeof W);
    for (int i = 0; i < n; i++) W[i * n + i] = 1;

    /* One-sided Jacobi: rotate pairs of columns until all are orthogonal. */
    bool turned = true;
    for (int sweep = 0; sweep < 60 && turned; sweep++) {
        turned = false;
        for (int p = 0; p < n - 1; p++)
            for (int q = p + 1; q < n; q++) {
                double a = 0, b = 0, c = 0;
                for (int i = 0; i < m; i++) {
                    const double x = A[i * n + p], y = A[i * n + q];
                    a += x * x;
                    b += y * y;
                    c += x * y;
                }
                if (fabs(c) <= DBL_EPSILON * sqrt(a) * sqrt(b)) continue;
                turned = true;
                const double z = (b - a) / (2 * c);
                const double t = (z >= 0 ? 1 : -1) / (fabs(z) + hypot(1, z));
                const double cs = 1 / hypot(1, t), sn = cs * t;
                for (int i = 0; i < m; i++) {
                    const double x = A[i * n + p], y = A[i * n + q];
                    A[i * n + p] = cs * x - sn * y;
                    A[i * n + q] = sn * x + cs * y;
                }
                for (int i = 0; i < n; i++) {
                    const double x = W[i * n + p], y = W[i * n + q];
                    W[i * n + p] = cs * x - sn * y;
                    W[i * n + q] = sn * x + cs * y;
                }
            }
    }
    double len[MAX_N];
    bool used[MAX_N] = {false};
    for (int j = 0; j < n; j++) {
        double a = 0;
        for (int i = 0; i < m; i++) a += A[i * n + j] * A[i * n + j];
        len[j] = sqrt(a);
    }
    for (int k = 0; k < n; k++) {
        int best = -1;
        for (int j = 0; j < n; j++)
            if (!used[j] && (best < 0 || len[j] > len[best])) best = j;
        used[best] = true;
        s[k] = len[best];
        for (int i = 0; i < n; i++) V[perm[i] * n + k] = W[i * n + best];
    }
}
