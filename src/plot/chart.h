#pragma once

#include "core/plotdata.h"
#include "q_util.h"
#include "session.h"

/* One chart of a session. The same code draws it in the window and in a picture. */
typedef enum { PE_CHART_FIT, PE_CHART_EQUATION, PE_CHART_RESIDUALS, PE_CHART_SENSITIVITY } PeChartKind;
typedef struct {
    PeChartKind kind;
    int eq;      /* equation slot */
    int input;   /* horizontal axis; -1 is the predicted value, for residuals only */
    int series;  /* sensitivity: which curve of the equation */
    bool ci, pi; /* bands to show where they exist */
    bool boot;   /* take them from the bootstrap when there is one, not from the fit */
} PeChart;

enum { PE_CHART_SERIES = 12 }; /* at most this many curves are drawn */
typedef struct {
    int n, total; /* curves drawn, and all there are */
    const PeSeries *series;
    bool ok; /* false: something could not be worked out */
    bool boot;      /* the bands come from the bootstrap */
    f64 bands_done; /* the share of them worked out so far; 1 when there is nothing left to do */
    int gaps;       /* places on the curves where the bootstrap gives no band */
    bool no_band;   /* it gives none anywhere */
} PeChartInfo;

/* Work out the numbers. They are kept until the view's version or the chart changes. */
PeChartInfo pe_chart_prepare(const PeView *v, const PeChart *c);
/* Bands from the bootstrap take a while. Spend about this long on them; true when they are ready. Until
 * then the chart is drawn without bands. */
bool pe_chart_bands(const PeView *v, const PeChart *c, f64 budget_ms);
/* Why the bootstrap gives no band somewhere, in a sentence; empty when it does everywhere. */
void pe_chart_gaps(const PeView *v, const PeChart *c, char *out, size_t cap);
/* Draw into the current window. interactive adds details under the mouse. */
void pe_chart_draw(const PeView *v, const PeChart *c, f32 height, bool interactive);
/* Drop what is kept. Versions belong to one session, so call this before showing another. */
void pe_chart_forget(void);
