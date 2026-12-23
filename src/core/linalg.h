#pragma once

#include "q_util.h"

/* Matrices are stored by row. n is at most 64 throughout. */

/* Householder QR of A (m >= n) with column pivoting, applied to b as well. Afterwards the upper
 * triangle of A holds R, b holds Q'b, and column i of R belongs to column perm[i] of A. b may be NULL. */
void pe_qr(f64 *A, int m, int n, f64 *b, int *perm);

/* Least-squares solution of A x = b, m >= n. Overwrites A and b. False when A is singular. */
bool pe_qr_solve(f64 *A, int m, int n, f64 *b, f64 *x);

/* Singular values s (largest first) and right singular vectors V (n x n, one per column) of A.
 * Overwrites A. */
void pe_svd(f64 *A, int m, int n, f64 *s, f64 *V);
