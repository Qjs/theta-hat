#ifndef PE_PLOTDATA_H
#define PE_PLOTDATA_H

#include "core/bind.h"

/* One curve of an equation against one input: a run and a set of values for the other inputs that
 * matter to the equation. */
typedef struct {
    int run;      /* the first run it applies to */
    bool any_run; /* the curve is the same for every run */
    double held[PE_MAX_INPUTS];
    bool matters[PE_MAX_INPUTS]; /* inputs, other than the moving one, that select this curve */
    double from, to;             /* range of the moving input in its data */
    char label[96];              /* names only what differs between the curves; may be empty */
} PeSeries;

/* The curves for the data, in order of appearance. eq and input are slots. Returns how many were
 * written, at most cap; total counts all. A measured equation uses only rows where it was
 * measured. */
int pe_plot_series(const PeDataset *d, const PeModel *m, int eq, int input, PeSeries *out, int cap, int *total);
/* Does this row of the data belong to the curve? */
bool pe_plot_series_has(const PeDataset *d, const PeSeries *s, int row);

/* Which inputs an equation depends on, directly or through others, and whether it differs by run. */
void pe_plot_depends(const PeModel *m, int eq, bool inputs[PE_MAX_INPUTS], bool *per_run);

#endif
