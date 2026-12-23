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

## Stage 2 · Bootstrap · after stage 1

Background workers without shared memory, residual, case and run resampling, bootstrap bands, project files.

*Done when* coverage tests pass, results match for one and several workers, and the interface stays responsive.

## Stage 3 · Likelihood · after stage 2

Built-in and custom objectives, censored values, parametric bootstrap.

*Done when* fitting censored data by `normal` recovers known parameters more accurately in simulation than dropping them.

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
| PE-007 Inference | Stage 1: linearized intervals in `src/core/stats`. Stage 2: bootstrap |
