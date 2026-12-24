#pragma once

#include "q_util.h"
#include "session.h"

/* The session behind a few plain functions, for programs instead of people. One use: model, files,
 * load, parameters, points, fit, then the results. A step that is refused adds an error and the
 * later ones do nothing, so a caller may run them all and read the errors in the result. */
typedef struct PeEngine PeEngine;

PeEngine *pe_engine_new(void); /* NULL without memory */
void pe_engine_free(PeEngine *e);

void pe_engine_model(PeEngine *e, const char *text);
/* bytes is copied. Call for each file, then pe_engine_load once. delim 0 detects the separator. */
void pe_engine_file(PeEngine *e, const char *name, const void *bytes, size_t len);
bool pe_engine_load(PeEngine *e, char delim, bool decimal_comma, bool first_row_is_data);
/* NaN leaves the start unset or a bound absent. False for a name that is not a parameter. */
bool pe_engine_param(PeEngine *e, const char *name, f64 start, f64 lo, f64 hi);

/* A point to predict at: its run, or NULL when the model does not differ by run, then a value for
 * each input. */
bool pe_engine_point(PeEngine *e, const char *run);
bool pe_engine_point_value(PeEngine *e, const char *input, f64 value);

/* Runs to the end. level is such as 0.95, starts 1 to 100, seed a whole number from 0 to 2^53. False
 * when it could not begin or failed; a fit that did not settle is true and says so in the result. */
bool pe_engine_fit(PeEngine *e, f64 level, int starts, f64 seed);

/* After pe_engine_fit, and also to the end. draw is "auto", "residuals", "fitted", "rows" or "runs"; auto takes
 * the residuals, or the fitted distribution when the objective names one. refits is 100 to 20000. The
 * results then hold the bootstrap too, and the limits of predictions and charts come from it. False
 * for a bad request, which is an error, and when this fit or data allow none, which is a warning. */
bool pe_engine_bootstrap(PeEngine *e, const char *draw, int refits, f64 seed);

/* A chart of the fit. kind is "fit", "equation", "residuals" or "sensitivity". NULL for equation or
 * x_axis takes the first that suits; residuals also go against "predicted". curve counts from 1 and
 * matters to sensitivity only. A fit without intervals gets no bands and says why in the picture. */
typedef struct {
    const char *kind, *equation, *x_axis;
    int curve;
    bool bands, dark;
    int width, height;
} PeEngineChart;
/* RGBA pixels, borrowed until the next call; NULL adds an error. Call after pe_engine_fit. */
const u8 *pe_engine_chart(PeEngine *e, const PeEngineChart *c);

/* JSON, borrowed until the next call; NULL without memory. See docs/mcp.md for the fields. */
const char *pe_engine_check_json(PeEngine *e);
const char *pe_engine_fit_json(PeEngine *e);
const char *pe_engine_predict_json(PeEngine *e);
const char *pe_engine_chart_json(PeEngine *e); /* the fit and a description of the last chart */

const PeSession *pe_engine_session(const PeEngine *e);
const char *pe_engine_help(const char *topic); /* "data-format" or "model-language", else NULL */
const char *pe_engine_version(void);
