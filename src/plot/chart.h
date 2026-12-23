#ifndef PE_CHART_H
#define PE_CHART_H

#include "core/plotdata.h"
#include "session.h"

/* One chart of a session. The same code draws it in the window and in a picture. */
typedef enum { PE_CHART_FIT, PE_CHART_EQUATION, PE_CHART_RESIDUALS, PE_CHART_SENSITIVITY } PeChartKind;
typedef struct {
    PeChartKind kind;
    int eq;      /* equation slot */
    int input;   /* horizontal axis; -1 is the predicted value, for residuals only */
    int series;  /* sensitivity: which curve of the equation */
    bool ci, pi; /* bands to show where they exist */
} PeChart;

enum { PE_CHART_SERIES = 12 }; /* at most this many curves are drawn */
typedef struct {
    int n, total; /* curves drawn, and all there are */
    const PeSeries *series;
    bool ok; /* false: something could not be worked out */
} PeChartInfo;

/* Work out the numbers. They are kept until the view's version or the chart changes. */
PeChartInfo pe_chart_prepare(const PeView *v, const PeChart *c);
/* Draw into the current window. interactive adds details under the mouse. */
void pe_chart_draw(const PeView *v, const PeChart *c, float height, bool interactive);
/* Drop what is kept. Versions belong to one session, so call this before showing another. */
void pe_chart_forget(void);

#endif
