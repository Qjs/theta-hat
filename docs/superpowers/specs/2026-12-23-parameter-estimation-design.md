# Theta-hat: design

Status: approved by Quincy, 2026-12-23, and section 8a with stage 1b (agent access), added afterwards from Quincy's question, on the same day with its plan. Items marked **(call)** were chosen by the author, not requested; correct any that are wrong.

## 1. Intent

Quincy did sensitivity analysis and nonlinear parameter estimation for engineering work and always wanted one tool for it: type a model, load data, and get estimates with confidence and prediction intervals that can be trusted, including by bootstrap. It runs locally in the browser on the same cimgui, SDL3 and OpenGL stack as their other apps.

**The tool is generic.** It fits whatever model the user types to whatever columns they load. No model, field of study, variable name or unit is built into the code. The only names with fixed meaning are the language's own keywords and functions, `run` as a grouping column, and `t` as time in ODE models. Adding a new kind of problem means typing a model, never changing the program.

### Goals

- User-typed algebraic and ODE models with several inputs, named sub-equations, fixed constants, and shared or per-run parameters.
- Exact derivatives, readable by the user, driving fits, sensitivities and intervals.
- Least squares, maximum likelihood, and user-written likelihoods.
- Linearized and bootstrap confidence and prediction intervals.
- A clear warning whenever the data cannot support a parameter or an interval.

### Examples

Examples are data files (model text, CSV and starting values) in `examples/`, loaded exactly as a user's own project would be. Each one exercises different features:

| Example | Exercises | Stage |
|---|---|---|
| Exponential decay with offset | One input, continuity with the starter demo; opens on first run | 1 |
| Michaelis-Menten kinetics | Saturating curve, correlated parameters | 1 |
| Arrhenius rate against time and temperature | Two inputs, sub-equation, fixed constant | 1 |
| Microbial heat inactivation (D and z values) | Sub-equation, shared and per-run parameters, censored values | 1, 3 |
| Logistic growth | Nonlinear ODE with a closed-form solution | 4 |
| Damped oscillator | Two-state ODE | 4 |

### Non-goals for this design

PDEs, DAEs, implicit equations, delay equations, random-effects or Bayesian models, unit checking, phone layouts, and any hosted server.

### Anti-goals

- A plausible number with no warning when the fit is unidentifiable, unconverged or at a bound.
- Data leaving the user's machine.
- User text being executed as code or inserted into HTML.

## 2. Approaches considered

| Approach | Trade-off | Outcome |
|---|---|---|
| **A. SymEngine derives, small C evaluator runs** | Readable exact derivatives and fast evaluation; adds a C++ dependency | **Chosen by Quincy** |
| B. Handwritten parser and automatic differentiation | Smallest build; no simplification or readable derivatives | Fallback. The instruction tape keeps the switch local |
| C. SymEngine evaluates everything | Least code; slower and ties the app to SymEngine | Rejected |

For equation entry, Quincy chose a **built-in cimgui editor** over an embedded Ghostty terminal. A browser cannot start the child process a terminal would display.

### Evidence from the throwaway test

Built with Emscripten 5.0.0 and run in Node, not yet in a browser. The code is not carried into the product.

- SymEngine 0.16.1, CVODES 7.9.0 and the test program: 1.49 MB WASM, 423 KB gzipped, without the UI.
- Value plus three derivatives per point: about 173 ns on the tape, 457 ns with SymEngine's evaluator.
- Derivatives matched hand-derived formulas to 2.7e-15 relative. CVODES matched a closed-form solution with a time-varying input to 7.4e-8 absolute at a relative tolerance of 1e-9.
- 5,000 refits of a three-parameter algebraic model to 60 points: 0.2 s. 500 refits with one 12-point ODE run added: 2.7 s.
- The test used one model. Other model shapes and stiff systems are untested.
- SymEngine reports only "syntax error", with no position, and accepts unknown functions.
- Boost 1.92 needs C++14 or later while SymEngine defaults to C++11. Build it as C++17. A cold SymEngine build used about 10 CPU-minutes.

## 3. Architecture

    model text -> parser -> syntax tree -> SymEngine bridge -> tape
    CSV files  -> data tables ----------------------------------+
                                                                v
         UI  <-  results  <-  statistics  <-  optimizer  <-  predictor
                                                          (algebraic or CVODES)

| Unit | Responsibility | Depends on |
|---|---|---|
| `src/core/lang` | Tokens, syntax tree, names, errors with line and column | libc |
| `src/sym` | Tree to SymEngine, differentiate, share subexpressions, emit tape. C interface; catches every C++ exception | SymEngine |
| `src/core/tape` | Validate and evaluate value and derivative instructions | libm |
| `src/core/data` | CSV tables, runs, time-varying inputs, censored values | libc |
| `src/core/predict` | Predictions and Jacobian rows, algebraic or ODE | tape, CVODES |
| `src/core/fit` | Least squares and likelihood optimizers | predict |
| `src/core/stats` | Rank, covariance, intervals, bootstrap | fit |
| `src/jobs` | Background work: Web Workers on web, threads natively | core |
| `src/ui`, `src/main.c` | Panes, plots, file access | all, cimgui, cimplot, SDL3 |

- Core code stays portable C99 with double precision, caller-owned buffers and no fast-math. UI code is C17, as in Epicycles. Only `src/sym` and vendored libraries are C++. **(call)**
- CMake builds native and web versions from the same source. Native exists for tests and desktop use. **(call)**
- **Workers do not use shared memory.** Threads in WASM need HTTP headers that GitHub Pages, where the sibling apps are hosted, does not let us set. Each worker is a separate instance of a small headless module. It receives the compiled tape and data and does not contain SymEngine. As built: only for the refits of a bootstrap, through `src/core/job` and `src/platform/helpers`; there is no `src/jobs`, and the desktop app has no threads.
- A tape is data. It is bounds-checked before use, including when a worker receives it.

## 4. Model language

An algebraic model:

    y = A*exp(-k*x) + B
    k = k_ref*exp(-E*(1/T - 1/T_ref))
    fixed T_ref = 300
    per_run A
    objective least_squares

An ODE model:

    d(C)/dt = -k*C^n
    init C = C0
    objective least_squares

- **Names.** A name matching a data column is an input or a measured output. A name with an equation is a sub-equation. `fixed` names are constants. Every other name is a fitted parameter, listed in the status pane and parameter table.
- **Typos cannot fit silently.** A new parameter has no start value, and fitting is blocked until every parameter has one.
- **Outputs.** An equation or ODE state whose name matches a measured column is compared with that column. Several outputs are allowed. Least squares treats them as sharing one error scale unless weights are given; the `normal` and `lognormal` objectives estimate a scale for each.
- **Operators.** `+ - * / ^`, right-associative `^`, and `-2^2 = -4`.
- **Functions.** `exp log log10 sqrt sin cos tan tanh abs min max if(condition, a, b)`. `log` is natural. Derivatives of `abs`, `min`, `max` and `if` follow the active branch; the status pane notes the kink.
- **Time.** ODEs use `t`. Every state needs an `init`, which may use parameters.
- **Errors** carry line, column and a plain message: unknown function, circular definition, missing `init`, duplicate name, excessive size or nesting.
- **Cross-check.** After compilation, a simple direct evaluator of the user's own syntax tree is compared with the tape at the data points. This catches bridge bugs and simplifications that change where a model is defined. A mismatch blocks the fit.
- **Domain failures** such as `log(-1)` name the equation and data row. They are never replaced by another value.

### Objectives

- `least_squares`, optionally `weights <column>`, where weights are inverse variances up to a scale.
- `normal`, `lognormal`, `gamma` and `poisson` likelihoods. The first three are least squares on transformed residuals, so one solver serves all; the size of the scatter follows from the minimum. They are words only after `objective`, since `gamma` is a common parameter name.
- Fits of the same measurements are kept side by side and ranked by AICc, which counts the scatter as a parameter. Least squares counts as normal. A change to the data empties the comparison.
- `loglik = <expression>`: the user's log-likelihood for one row, written with `obs`, `pred`, inputs and parameters. It is the user's job to supply a valid likelihood; the tool says so.
- **Censored values.** Dropped from the plan on 2026-12-23: the user decides about them before a fit, and the app refuses such cells. The original idea: `<1.0` or `>1.0` in a measured column means below or above that limit. This needs `normal` or `lognormal`, which use the probability of falling beyond the limit. Least squares refuses the data and suggests `normal`.

## 5. Data

- **Observations:** CSV with a header row of names. An optional `run` column groups rows; without it, all rows are one run.
- **Time-varying inputs** (called profiles below)**:** CSV with `run`, `t` and one or more input columns. Inputs are interpolated linearly between recorded points. Observations outside the profile's time range are an error, never extrapolated.
- **Algebraic models** read every input from the observation row, so inputs may differ on every row.
- **ODE models** read each input from the run's profile. Without a profile, the input must be the same on every row of that run.
- Runs with constant inputs and runs with profiles can be fitted together in one ODE model, sharing parameters.
- Attaching a profile to an algebraic model is an error that explains the ODE form is needed.
- Limits **(call)**: 10,000 observations, 100,000 profile points, 64 free parameters after per-run expansion, 16 states, 8 MB per file. Exceeding one gives an error, not truncation.

### Loading **(call)**

- Four ways in: drop files on the window, the Open data button, paste cells copied from a spreadsheet, or type into the data table. Files are read locally and never uploaded.
- Accepted: UTF-8 text separated by commas, tabs or semicolons. Quoted fields, a byte-order mark, blank lines and Windows line endings are fine.
- **Preview first.** Every file or paste opens a preview showing the first rows, detected separator, column names and any problems. The user confirms whether it holds observations or time-varying inputs. Nothing changes until they press Import.
- Names the model language cannot use are adjusted visibly, for example `Temp (C)` becomes `Temp_C`. If the first row is all numbers, the user names the columns.
- Several files with the same columns can be imported together. If they have no `run` column, each file becomes a run named after it.
- Importing replaces the table or adds to it, as the user chooses. Either one clears old fit results.

### Explaining the format to users

Requested by Quincy: someone new must be able to prepare a valid file using only what the app shows them.

- With no data loaded, the Data pane shows a small example table, the accepted formats and the four ways to load.
- A **Data format** button in the Data pane and import preview opens a help page covering: the header row, one row per observation, `run`, time-varying inputs, blanks, censored values, decimal marks, limits, and exporting CSV from a spreadsheet. Each rule has a short valid and invalid example.
- **Save template** writes a CSV with the right column names for the current model, or a generic one if there is no model yet.
- The Data pane marks each column as input, measured output, run, time or unused, so users can see how the model reads their file.
- Every rejection says what is wrong, where it is, and how to fix it, with a link to the matching help rule.
- The model language has a matching help page with syntax, functions and examples.
- Help is bundled and works offline. Its valid and invalid examples run through the real importer in tests, so help and behaviour cannot drift apart.
- Help describes only what the current stage supports.

### Rejecting bad data

Checks happen at two points, because a file can be well formed and still not suit the model.

| When | Problem | Result |
|---|---|---|
| Import | Spreadsheet file (`.xlsx`, `.ods`), UTF-16, binary or empty | Refused, with how to export CSV |
| Import | Rows with differing column counts, unclosed quote, duplicate names, limit exceeded | Refused, listing the lines |
| Import | Decimal commas such as `1,5` | Flagged; the user chooses decimal comma in the preview or cancels. Never guessed |
| Import | Text in a cell, such as a notes column | Imported and marked as not numeric |
| Model check | A column the model uses contains text, `NaN`, infinity or an out-of-range number | Fit blocked, listing the cells |
| Model check | Blank input, `run` or `t` | Fit blocked, listing the cells |
| Model check | Blank measurement | Skipped for that output only; the count is always shown |
| Model check | No column matches an equation, or a profile is missing or too short | Fit blocked, naming the column or run |

- A refused import changes nothing: existing data and results stay.
- Messages give file, line, column name and the offending text, for example `trial2.csv line 14, column y: "12.3.4" is not a number`. The first 20 are listed, with a total count.
- A number must use the whole cell. `12abc` and hexadecimal are not numbers, and parsing does not depend on the computer's locale.
- Cell text is only ever displayed as plain text, never run or used as a formula.
- Project files get the same checks, plus a version check. Models inside them are recompiled from text. As built: `src/project`, a text file in parts such as `[model]` and `[data]`; results are never opened as results, only compared with a new fit.

## 6. Fitting

- **Least squares:** scaled Levenberg-Marquardt solved with QR, box bounds, and optional multi-start from seeded points inside the bounds.
- **Likelihood:** a bounded quasi-Newton method on exact gradients. Covariance uses the observed information matrix: symbolic second derivatives for algebraic models, differences of exact gradients for ODE models.
- **ODEs:** CVODES BDF with forward sensitivities included in error control. The solver stops and restarts at every profile point. Default relative tolerance 1e-8 **(call)**, adjustable. Switching on a state value through `if` is allowed with a warning that accuracy may suffer.
- Every fit ends with a reason: converged, iteration limit, no progress, domain failure, integration failure, rank deficient or cancelled. Only `converged` shows as success.
- A failed fit clears old estimates, plots and intervals.

## 7. Sensitivity and intervals

- **Sensitivity plots:** scaled coefficients `p * dy/dp` against any input, one curve per parameter, in the output's units. Proportional curves reveal parameters that cannot be separated.
- **Identifiability:** rank and condition number from the scaled Jacobian, plus the correlation matrix. When rank is lost, the message names the parameters involved, for example `a` and `b` in `y = a*b*x`.
- **Linearized intervals:** shown immediately after a fit, using n minus rank degrees of freedom. Suppressed for rank deficiency, an estimate at a bound, or no degrees of freedom.
- **Bootstrap,** run on request in the background with progress and cancel:

| Method | Use | Restriction |
|---|---|---|
| Residual | Independent errors, equal variance after weighting | Not for censored values or likelihood objectives |
| Case | Independent rows, unequal variance | |
| Run | Rows within a run are correlated | Warns below 10 runs **(call)** |
| Parametric | Likelihood objectives | Not for custom `loglik`, which has no sampler |

- When run bootstrap draws a run twice, each copy has its own per-run parameters.
- Defaults **(call)**: 2,000 replicates, 95% level, percentile intervals, with BCa available where the method allows. As built: percentiles set wider for few data, so that a straight line gets the interval of Student's t; residuals are corrected for leverage. No BCa: in simulations these intervals held the truth 94 to 98% of the time.
- **Prediction intervals** combine parameter uncertainty with a new draw of observation error. The label says whether they are for a new observation in an existing run. If the model has per-run parameters, predictions for a *new* run need a random-effects model, so the tool asks for their values rather than implying they are known.
- Bands on sub-equations use the same machinery. As built: a prediction band adds one drawn error to each refit, from the residuals slightly blurred for least squares, or from the fitted distribution. No band is given where any refit has no value.
- Every replicate gets its own random stream from the seed and its index, so results do not depend on the number of workers. The seed is shown and saved.
- Failed refits are counted and reported. Above 5% **(call)**, intervals carry a warning.

## 8. Interface

    ┌ Model ─────────────────────────┬ Plots ─────────────────────────┐
    │ editor with syntax colours     │ data, fit, CI and PI bands     │
    │ and underlined errors          │ sub-equations, residuals,      │
    │                                │ sensitivities, bootstrap       │
    ├ Status ────────────────────────┼ Data ──────────────────────────┤
    │ model check, fit progress,     │ observations and profiles      │
    │ warnings, click to jump        ├ Parameters ────────────────────┤
    │                                │ start, bounds, estimate, CI    │
    └────────────────────────────────┴────────────────────────────────┘

- The model text defines equations, fixed values, per-run parameters and the objective. Start values and bounds live in the parameter table and survive edits by name.
- The model is checked shortly after typing stops. Fitting starts only on request.
- The Derivatives view shows each equation and its symbolic derivatives as formulas. The plotted equation stands above its plot as a formula, with the fitted values in it when the fit is sound.
- Data loading follows section 5. Projects save as one JSON file with model text, data, starts, bounds, seed and settings. Results are saved or copied as text to read: estimates as value ± one standard error (CI lower, CI upper), on screen in the same form and apart from the start values and bounds, and predictions at the measurements with CI and PI. ± is the standard error, not the interval, so a value can be pasted into tools that read it as a standard uncertainty. (Changed from CSV on 2026-12-23.)
- An Examples menu lists the bundled examples. Synthetic data is labelled as such.

## 8a. Agent access through MCP

An engineer working with an AI agent can have it send data and an equation and get back text, numbers and a graph, using the same engine as the app. Chosen as the next stage on 2026-12-23.

- A local MCP server over standard input and output. A thin Node program loads the headless engine as WASM, so the maths keeps the same sandbox as in the browser. **(call)**
- **No npm packages at run time.** The protocol part needed here is small, and a plain `node server.mjs` has nothing to install or update. The official MCP client is used in tests only, to prove compatibility. **(call)**
- **Old and new clients.** Revision 2026-07-28 dropped the opening handshake and made every request independent. The server speaks that revision and the handshake of 2025-11-25 and 2025-06-18.
- **Tools:**

| Tool | Takes | Returns |
|---|---|---|
| `describe_format` | Topic | The app's own help on data and model syntax |
| `check_model` | Model, optional data | Roles of each name, missing starts, located errors, what was read from the data |
| `fit_model` | Model, data, starts, bounds, level | Status, estimates, intervals, correlations, warnings |
| `predict` | As `fit_model`, plus new input values | Predictions with confidence and prediction intervals |
| `plot` | As `fit_model`, plus plot type and axes | PNG graph, drawn by the app's own plotting code, and a short text description |

- `predict` and `plot` fit again from the given starts, because calls share no state and an interval needs the data as well as the estimates. Passing earlier estimates as starts makes that immediate. **(call)**
- **Data** is inline CSV for small sets or a file path for larger ones. Paths are better: an agent retyping a long table can alter digits. The server reads only inside folders named when it is started. With none named, it accepts inline data only. It returns the row count and column ranges it read so mistakes show. The protocol's own "roots" feature is deprecated and was never an access control, so it is not used.
- Results come as readable text and as structured values. An unconverged or unidentifiable fit returns its warning first and leaves out intervals, so an agent cannot report them as sound.
- Each result includes the model, options, seed and engine version. Once project files exist, a fit can also be saved as one, for a person to open and check in the app.
- Calls are independent: no state is kept between them. Each runs in its own worker with its own memory, which is discarded when it ends, times out or is cancelled. Nothing is sent over the network and no file is written. Whatever the agent sends or receives is still visible to the agent's own provider; the documentation says so.

## 9. Verification

- **Reference fits:** NIST StRD nonlinear regression problems, chosen across difficulty levels and compared with certified estimates and standard deviations. Tolerances are stated per problem.
- **Every bundled example:** true values recovered from noise-free data.
- **ODEs:** first-order decay, logistic growth and the damped oscillator match their closed forms; a time-varying input matches a closed form; a standard stiff problem matches published values; an ODE and its algebraic equivalent give the same fit.
- **Genericity:** randomly generated valid models are compiled and their derivatives checked numerically. Renaming every variable in a model leaves its results unchanged within tolerance.
- **Derivatives:** compared with hand-derived formulas and central differences.
- **Intervals:** simulated data sets confirm that 95% intervals cover the truth about 95% of the time, within the simulation's own error. This runs natively as a separate slow test.
- **Failures:** redundant parameters, flat data, poor starts, domain errors, too few rows, censored values with least squares, malformed files, and cancel during bootstrap. Each must recover without stale results.
- **Data files:** a set of good and bad files covers every row of the rejection table, checking the message and that existing data survives. The CSV and project readers are also tested with random and truncated input.
- **MCP:** results equal the app's for every example; bad input gives the same located messages; paths outside the allowed folders are refused, including through `..` and symbolic links.
- **Native and WASM:** the same tests run in both, with explicit tolerances. The UI is exercised in a real browser each stage.

## 10. Stages

Each stage ships something usable and gets its own implementation plan.

1. **Algebraic models in the browser.** Build system, app shell, editor, algebraic models, multi-column data, least squares, identifiability, sensitivities, linearized intervals. *Done when* all four stage 1 examples and a model typed from scratch fit end to end in a browser with no model-specific code, chosen NIST problems pass, and redundant parameters are diagnosed.
1b. **MCP server.** The tools in section 8a for algebraic models. Later stages extend the same tools. *Done when* an MCP client can check, fit, predict and plot a typed model from a CSV file.
2. **Bootstrap.** Workers, all resampling methods that apply to least squares, prediction bands, project files. *Done when* coverage tests pass, results match for one and several workers, and the UI stays responsive.
3. **Likelihood.** Built-in and custom objectives, parametric bootstrap. Censored values were dropped, and with them the original *done when*; see the backlog.
4. **ODE models.** CVODES, several states, time-varying inputs, joint fits. *Done when* the ODE examples match their closed forms, and runs with constant and time-varying inputs fit together.

Until a stage arrives, its syntax gives a clear "not supported yet" error. ODEs come last, but the predictor interface, run structure and data tables are designed for them in stage 1.

## 11. Effect on the existing repository

- The current line and decay demo and its ABI keep working and tested until stage 1 is accepted. It is then removed in its own change, if Quincy agrees.
- `AGENTS.md` currently assumes HTML results, SVG charts and no C++. Stage 1 updates those boundaries and keeps the numerical and privacy rules.
- `docs/BACKLOG.md` is rewritten around these stages. Existing acceptance criteria carry over: PE-001 to PE-006 into stage 1, PE-007 into stages 1 and 2.
- New dependencies, pinned: SymEngine and SUNDIALS CVODES (stage 4), Boost.Multiprecision headers, cimgui, cimplot, cJSON (stage 2) and Unity for tests. Native builds use the system SDL3, as Epicycles does. Licences are recorded when each is added.
- CI caches the SymEngine build.

## 12. Left to the builder

Internal data structures, file splits within a unit, tape encoding, the exact status wording, colours, and how the editor draws highlights over cimgui's text input.
