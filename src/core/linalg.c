#include "core/linalg.h"
#include "q_util.h"

#include <float.h>
#include <math.h>
#include <string.h>

enum { MAX_N = 64 };

void pe_qr(f64 *A, int m, int n, f64 *b, int *perm) {
    f64 left[MAX_N] = {0}; /* squared length of each column from row k down */
    for (int j = 0; j < n; j++) perm[j] = j;
    for (int i = 0; i < m; i++)
        for (int j = 0; j < n; j++) left[j] += A[i * n + j] * A[i * n + j];
    for (int k = 0; k < n; k++) {
        int p = k;
        for (int j = k + 1; j < n; j++)
            if (left[j] > left[p]) p = j;
        if (p != k) {
            for (int i = 0; i < m; i++) {
                const f64 t = A[i * n + k];
                A[i * n + k] = A[i * n + p];
                A[i * n + p] = t;
            }
            const int t = perm[k];
            perm[k] = perm[p];
            perm[p] = t;
            left[p] = left[k];
        }
        f64 len = 0;
        for (int i = k; i < m; i++) len += A[i * n + k] * A[i * n + k];
        len = sqrt(len);
        if (len == 0) return; /* the rest is zero */

        /* Reflect column k onto the diagonal. The reflector v overwrites the column for now. */
        const f64 head = A[k * n + k], diag = head > 0 ? -len : len;
        const f64 tau = 1 / (len * (len + fabs(head)));
        A[k * n + k] = head - diag;
        f64 dot[MAX_N] = {0}, dot_b = 0;
        for (int i = k; i < m; i++) {
            const f64 v = A[i * n + k];
            for (int j = k + 1; j < n; j++) dot[j] += v * A[i * n + j];
            if (b) dot_b += v * b[i];
        }
        for (int j = k + 1; j < n; j++) left[j] = 0;
        for (int i = k; i < m; i++) {
            const f64 v = A[i * n + k] * tau;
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

bool pe_qr_solve(f64 *A, int m, int n, f64 *b, f64 *x) {
    int perm[MAX_N];
    f64 y[MAX_N];
    pe_qr(A, m, n, b, perm);
    const f64 tiny = 4 * m * DBL_EPSILON * fabs(A[0]);
    for (int i = n - 1; i >= 0; i--) {
        const f64 r = A[i * n + i];
        if (!(fabs(r) > tiny)) return false;
        f64 t = b[i];
        for (int j = i + 1; j < n; j++) t -= A[i * n + j] * y[j];
        y[i] = t / r;
    }
    for (int i = 0; i < n; i++) x[perm[i]] = y[i];
    return true;
}

void pe_svd(f64 *A, int m, int n, f64 *s, f64 *V) {
    /* A tall matrix has the same singular values and right vectors as its R factor. */
    int perm[MAX_N];
    if (m > n) {
        pe_qr(A, m, n, NULL, perm);
        m = n;
    } else {
        for (int j = 0; j < n; j++) perm[j] = j;
    }
    f64 W[MAX_N * MAX_N];
    memset(W, 0, sizeof W);
    for (int i = 0; i < n; i++) W[i * n + i] = 1;

    /* One-sided Jacobi: rotate pairs of columns until all are orthogonal. */
    bool turned = true;
    for (int sweep = 0; sweep < 60 && turned; sweep++) {
        turned = false;
        for (int p = 0; p < n - 1; p++)
            for (int q = p + 1; q < n; q++) {
                f64 a = 0, b = 0, c = 0;
                for (int i = 0; i < m; i++) {
                    const f64 x = A[i * n + p], y = A[i * n + q];
                    a += x * x;
                    b += y * y;
                    c += x * y;
                }
                if (fabs(c) <= DBL_EPSILON * sqrt(a) * sqrt(b)) continue;
                turned = true;
                const f64 z = (b - a) / (2 * c);
                const f64 t = (z >= 0 ? 1 : -1) / (fabs(z) + hypot(1, z));
                const f64 cs = 1 / hypot(1, t), sn = cs * t;
                for (int i = 0; i < m; i++) {
                    const f64 x = A[i * n + p], y = A[i * n + q];
                    A[i * n + p] = cs * x - sn * y;
                    A[i * n + q] = sn * x + cs * y;
                }
                for (int i = 0; i < n; i++) {
                    const f64 x = W[i * n + p], y = W[i * n + q];
                    W[i * n + p] = cs * x - sn * y;
                    W[i * n + q] = sn * x + cs * y;
                }
            }
    }
    f64 len[MAX_N];
    bool used[MAX_N] = {false};
    for (int j = 0; j < n; j++) {
        f64 a = 0;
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
