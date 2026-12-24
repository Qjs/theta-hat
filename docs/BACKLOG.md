# Implementation queue

The design and the reasons for this order are in `docs/superpowers/specs/2026-12-23-parameter-estimation-design.md`. Each stage ships something usable and gets its own plan before work starts.

## Stage 1 · Algebraic models in the browser · accepted 2026-12-23

Editor, CSV import, SymEngine derivatives, least squares, identifiability, sensitivities, linearized intervals and plots.

*Done when* all four examples and a model typed from scratch fit end to end in a browser with no model-specific code, the chosen NIST problems pass, and redundant parameters are diagnosed.

Known gaps, found in review and not yet fixed:

- Several starts work in the solver and through MCP but have no control in the app.
- The saved report rounds its numbers. Full precision is available only through MCP.
- The correlation matrix is worked out and given through MCP but not shown in the app.
- With measured columns of very different size, a parameter that affects only the small one can be reported as having no effect.
- From a start very far away, a nearly flat parameter can stall the whole fit. The app says so and asks for other starts.

Still to do, in its own change and only with the owner's agreement: remove the original demo (`src/app.c`, `src/fit.*`, `web/index.html`, `web/main.mjs`, `web/bridge.mjs`, `tests/test.c`, `tests/smoke.mjs`, `Makefile`) and its rules in `AGENTS.md`.

## Stage 1b · MCP server · merged 2026-12-23

Let an AI agent send data and a model and get back numbers, text and a plot, using the same engine. See section 8a of the design.

*Done when* an MCP client can check, fit, predict and plot a typed model from a CSV file.

Known gaps, found in review and not yet fixed:

- `check_model` and the app say a model is ready to fit when a start value lies outside its bounds. The fit then refuses it with a clear message.
- A sensitivity picture of more than 12 parameters shows the first 12 without saying so.
- If memory runs out while a chart is worked out, an empty chart can be returned as good.
- Notes on reading a CSV file name the app's controls ("First row is data"), not the tool's `data_options`.
- The message about an unknown run does not list the runs.
- Pictures: letters outside Latin show as `?` in the legend; tick labels repeat when an axis covers a tiny range of large numbers; the legend hides much of a very small picture.
- A run name with invisible characters is written out in results, and `predict` does not accept that written form.
- Tried with Claude Code on Linux only: a fit with a graph, a model the data cannot determine, and a file with decimal commas. Other agents, Windows and macOS are untested.

## Stage 2 · Bootstrap · done

Done: residual, row (case) and whole-run resampling in `src/core/bootstrap`, run between frames with progress and cancel; histograms and a comparison with the intervals of the fit; coverage simulations (`ctest -L slow`). Every refit has its own random numbers, so the result does not depend on how the work is divided. Confidence and prediction bands for curves and sub-equations from the same refits, worked out between frames; bootstraps through the MCP tools `fit_model`, `predict` and `plot`.

Project files in `src/project`: one `.theta` text file with the model, data, start values and settings, read strictly and opened only as a whole; a new fit is compared with the saved estimates.

In the browser, web workers without shared memory do the refits (`src/core/job`, `src/platform/worker.c`, `web/worker.js`). Each gets the tape and the numbers, and answers with ranges of refits; the result is the same to the last bit for any number of workers, and when they fail the app does the rest between frames. Measured on 8 cores with 3,000 rows and 7 parameters: 2,000 refits in 2.5 s with 7 workers, 17 s without. Single fits stay on the page: with 10,000 rows and 22 parameters one takes 0.14 s, with no step over 33 ms. The desktop app still refits between frames.

Later, if wanted: threads for the desktop app and the MCP server, recovery after a reload, and project files through MCP.

*Done when* coverage tests pass, results match for one and several workers, and the interface stays responsive.

## Stage 3 · Likelihood · in progress

Done: normal, lognormal and gamma objectives in `src/core/likelihood`, solved as least squares on residuals chosen so that both have the same optimum; intervals and bands for each; draws from the fitted distribution in the bootstrap; fits of the same data ranked by AICc in `src/core/compare`, with a histogram in the Compare tab; the `time-to-failure` example; coverage and selection simulations (`ctest -L slow`).

Data with too little variation (owner, 2026-12-23): a fit names parameters that are only weakly determined (interval wider than half the value on either side, and a variance inflation factor above 10 or an input that varies by less than 1%), inputs that are constant, nearly constant, in step with another or constant within runs, and a measured column whose scatter is less than a tenth of another's. A fit that never settles gets the same explanation.

`objective least_squares weights by_column` (owner, 2026-12-23: an option, off by default) weights each measured column by its own scatter: greatest likelihood for normal errors, found inside `src/core/fit` by updating the variances whenever the parameters have settled. Bootstraps, workers, bands and AICc follow it.

Still to do: several measured columns with lognormal or gamma errors; weights with these objectives; Poisson and custom objectives; likelihood intervals; comparisons through MCP.

Not planned (owner, 2026-12-23): fitting censored values such as `<0.5`. What to do with them is the user's decision before a fit. The app refuses such a cell and names its row; it never drops or replaces one by itself.

*Done when* to be agreed; the earlier criterion was about censored values.

## Stage 4 · Differential equations · after stage 3

CVODES, several states, inputs that vary over time, joint fits.

*Done when* the ODE examples match their closed forms, and runs with constant and time-varying inputs fit together.

## Where the earlier issues went

| Issue | Now |
|---|---|
| PE-001 Structured fit results | Stage 1: `PeFit` and `PeView`; results are cleared on any change |
| PE-002 Residual diagnostics | Stage 1: Residuals tab |
| PE-003 Expression evaluator | Stage 1: `src/core/lang`, `src/core/tape` |
| PE-004 Forward derivatives | Stage 1: symbolic derivatives in `src/sym` instead |
| PE-005 Nonlinear least squares | Stage 1: `src/core/fit` |
| PE-006 Interactive model editor | Stage 1: `src/ui/editor` |
| PE-007 Inference | Stage 1: linearized intervals in `src/core/stats`. Stage 2: `src/core/bootstrap` for parameters and bands |
