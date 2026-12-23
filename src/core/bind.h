#ifndef PE_BIND_H
#define PE_BIND_H

#include "core/model.h"
#include "core/table.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The numbers a fit needs, taken from the table columns the model uses. */
typedef struct {
    int nrow, nobs, nrun, ninput;
    double *in;             /* nrow x ninput */
    int *row_run;
    char (*run_names)[PE_NAME_CAP];
    int *obs_row, *obs_eq;  /* one entry per measured value; obs_eq is an equation slot */
    double *obs_y, *obs_w;
    int skipped[PE_MAX_EQUATIONS]; /* blank measurements of each equation */
} PeDataset;

/* Messages hold the table row and column, counted from 1, in line and col. */
bool pe_bind(const PeModel *m, const PeTable *t, PeDataset *out, PeDiags *d);
void pe_dataset_free(PeDataset *s);

#ifdef __cplusplus
}
#endif
#endif
