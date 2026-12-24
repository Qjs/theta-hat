#pragma once

#include "q_util.h"
#include "session.h"

/* A value and its standard error: "4.012 ± 0.071". The error has two significant digits and the
 * value as many decimals. Very large or small values share an exponent: "3.100e+10 ± 0.042e+10". */
void pe_format_estimate(f64 value, f64 se, char *out, size_t cap);

/* One fitted parameter, ready to show: "A" or "b [run 1]", "4.012 ± 0.071" and "(3.860, 4.164)".
 * Without sound intervals the estimate stands alone and interval is empty. v must have results. */
typedef struct {
    char label[2 * PE_NAME_CAP + 4], estimate[112], interval[112];
} PeReportRow;
void pe_report_row(const PeView *v, int i, PeReportRow *out);

/* The number to show for a name of the model in the fitted equations: the estimate, with the digits
 * pe_report_row gives it, or a fixed value. Empty for every other name, for a parameter that has one
 * value per run, and for all of them when the fit is not to be relied on. */
void pe_report_value(const PeView *v, int name, char *out, size_t cap);

/* What a finished bootstrap adds to a row: the estimate less its bias with the bootstrap's standard
 * error, its interval, and how much wider or narrower that is than the row's, such as "+12%". All
 * are "-" where the bootstrap says nothing about the parameter. v must have a bootstrap. */
typedef struct {
    char estimate[112], interval[112], change[24];
} PeReportBoot;
void pe_report_boot_row(const PeView *v, int i, PeReportBoot *out);
/* In words: do the bootstrap and the intervals of the fit agree, and is there bias that matters? */
void pe_report_boot_verdict(const PeView *v, char *out, size_t cap);
const char *pe_report_boot_method(PeBootMethod m); /* "residuals", "rows" or "whole runs" */

/* The spread of the measurements that a likelihood objective estimates too, as one more row: "Shape
 * of y" and so on. False when there is none to show, as for least squares. */
bool pe_report_scatter_row(const PeView *v, PeReportRow *out);
/* "Log-likelihood -16.697, AICc 39.108". Empty, and false, unless the fit has sound intervals; AICc is
 * left out where there are too few measurements for it. */
bool pe_report_likelihood(const PeView *v, char *out, size_t cap);
/* In words: which of the compared fits the data favour, and how clearly. */
void pe_report_compare_verdict(const PeView *v, char *out, size_t cap);
const char *pe_report_objective(const PeCompared *f); /* "Least squares", "Gamma" */
/* "Residual standard deviation of y: 0.12" for measured equation eq when weights go by column. False otherwise. */
bool pe_report_column_sd(const PeView *v, int eq, char *out, size_t cap);

/* The result as text to read. Intervals appear only when the fit supports them; otherwise the text
 * says why not. At most max_points measurements are listed with their predictions, and the text
 * says how many were left out. alone adds the model, how the fit went and its warnings, for a file
 * read by itself. Caller frees; NULL without results or memory. */
char *pe_report(const PeSession *s, bool alone, int max_points);
