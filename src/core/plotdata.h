#pragma once

#include "core/bind.h"
#include "q_util.h"

/* One curve of an equation against one input: a run and a set of values for the other inputs that
 * matter to the equation. */
typedef struct {
    int run;      /* the first run it applies to */
    bool any_run; /* the curve is the same for every run */
    f64 held[PE_MAX_INPUTS];
    bool matters[PE_MAX_INPUTS]; /* inputs, other than the moving one, that select this curve */
    f64 from, to;                /* range of the moving input in its data */
    char label[96];              /* names only what differs between the curves; may be empty */
} PeSeries;

/* The curves for the data, in order of appearance. eq and input are slots. Returns how many were
 * written, at most cap; total counts all. A measured equation uses only rows where it was
 * measured. */
int pe_plot_series(const PeDataset *d, const PeModel *m, int eq, int input, PeSeries *out, int cap, int *total);
/* Does this row of the data belong to the curve? */
bool pe_plot_series_has(const PeDataset *d, const PeSeries *s, int row);

/* The residual to look at: the difference, log(y/m) for the lognormal, or (y - m)/m for the gamma, so
 * that a good model leaves an even band for each. */
f64 pe_plot_residual(PeObjective o, f64 y, f64 m);

/* Bars for the spread of n sorted values. A few very distant values would squeeze the rest into one
 * bar, so they are left out and counted in outside. */
enum { PE_MOST_BINS = 50 };
typedef struct {
    f64 from, width; /* of the first bar, and of each */
    int bins, most;  /* most: the tallest bar */
    int count[PE_MOST_BINS];
    int outside;
} PeHistogram;
bool pe_histogram(const f64 *sorted, int n, PeHistogram *out); /* false when there is no spread to show */

/* Which inputs an equation depends on, directly or through others, and whether it differs by run. */
void pe_plot_depends(const PeModel *m, int eq, bool inputs[PE_MAX_INPUTS], bool *per_run);
