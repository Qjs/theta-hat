# Stage 1: Algebraic Models in the Browser Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A browser app where a user types any algebraic model, imports CSV data with clear guidance, fits it by least squares, and sees estimates, sensitivities and linearized intervals.

**Architecture:** A headless core parses the model, binds it to a table, and fits it through an instruction tape. A small C++ bridge uses SymEngine to produce that tape. A headless session object owns all state and the cimgui UI only displays it, so nearly everything is tested without a window. The proposed MCP server (spec section 8a) will reuse the session, so nothing in `src/session.*` or `src/core/plotdata.*` may depend on the UI.

**Tech Stack:** C99 core, C17 UI, C++17 bridge, SymEngine 0.16.1, cimgui, cimplot, SDL3, OpenGL 3.3/WebGL2, CMake 3.25+, Emscripten 5.0.0, Unity.

**Spec:** `docs/superpowers/specs/2026-12-23-parameter-estimation-design.md`

## Global Constraints

- **Generic only.** No model, field of study, variable name or unit in `src/`. Example-specific content lives only in `examples/`.
- Core is portable C99, double precision, no fast-math, no recursion deeper than 128. No SDL, browser or file access in `src/core` or `src/sym`.
- Core allocates only in `*_read`, `*_build`, `*_compile`, `*_begin` and `*_import` functions, each with a matching `*_free`. Never inside solver iterations.
- User text is never executed or placed in HTML. Files never leave the machine.
- Limits: 10,000 observations, 64 free parameters after per-run expansion, 8 MB per file, 64 KiB of model text, 4,096 syntax nodes, 64-byte names. Exceeding one is an error, never truncation.
- Native and WASM run the same tests with explicit tolerances.
- The existing `make check` demo keeps passing in every task. Do not edit `src/fit.*`, `src/app.c`, `web/index.html`, `web/main.mjs` or `web/bridge.mjs`.
- Syntax from later stages (`d(...)/dt`, `init`, likelihood objectives, `loglik`) gives `not supported yet`. Help describes only what works in this stage.
- `AGENTS.md` reserves commits for the user. Commit steps apply only once Quincy has agreed to local commits on a feature branch. Never push.

## Review Focus

1. **`x = 0` with a fitted exponent** (`y = a*x^n`): the exponent's derivative is 0, not NaN, and the fit works. Task 4.
2. **Spreadsheet leftovers** (trailing `,,,` columns and rows): dropped with a note, not refused as uneven rows. Task 5.
3. **Model name differs from a column only by case or spacing** (`temp` and `Temp`): the user is asked "did you mean column Temp?" instead of quietly getting a new parameter. Task 3.
4. **Editing the model or data during a fit:** the fit is cancelled and no old result appears. Task 9.
5. **A start value of 0, and parameters differing by 1e20 in size:** both fit. Task 7.

## File Structure

| Path | Responsibility |
|---|---|
| `CMakeLists.txt`, `cmake/PeWarnings.cmake`, `cmake/PeEmbed.cmake` | Build; helpers copied from Epicycles and renamed |
| `external/{cimgui,cimplot,Unity,symengine}` | Submodules |
| `src/core/diag.{h,c}` | Located messages |
| `src/core/lang.{h,c}` | Tokens, syntax tree, direct evaluator |
| `src/core/model.{h,c}` | Name roles and dependencies |
| `src/core/tape.{h,c}` | Validate and evaluate instructions |
| `src/sym/sym.{h,cpp}` | SymEngine bridge |
| `src/core/csv.{h,c}` | Bytes to raw table |
| `src/core/table.{h,c}` | Import, merge, cell edits, export |
| `src/core/bind.{h,c}` | Table and model to numeric dataset |
| `src/core/linalg.{h,c}`, `src/core/fit.{h,c}` | QR, SVD, Levenberg-Marquardt. Compiled only into `pe_core`; the demo's `src/fit.*` is separate |
| `src/core/stats.{h,c}` | Rank, covariance, intervals, bands, sensitivities |
| `src/core/plotdata.{h,c}` | Which series to draw for a chosen equation and axis |
| `src/session.{h,c}` | Application state without a window |
| `src/ui/{app,editor,data_pane,params_pane,plots,help,theme}.{h,c}`, `src/main.c` | Interface |
| `src/platform/files.{h,c}`, `web/shell.html` | Open, save, paste |
| `help/*.md`, `examples/<name>/{model.txt,data.csv,params.csv}` | Embedded content |
| `tests/unit/`, `tests/data/`, `tests/wasm/run.mjs` | Tests |

---

### Task 1: Build system and located messages

**Files:** Create `CMakeLists.txt`, `cmake/*`, `.gitmodules`, `src/core/diag.{h,c}`, `tests/unit/{CMakeLists.txt,test_main.c,test_diag.c}`, `tests/wasm/run.mjs`. Modify `.gitignore` (add `/build-web/`).

**Interfaces, produces:**

```c
typedef struct { int line, col, len; char msg[240]; } PeDiag;            /* 1-based; line 0 = no location */
typedef struct { PeDiag items[20]; int n; int total; } PeDiags;          /* stores 20, counts all */
void pe_diag_clear(PeDiags *d);
void pe_diag_add(PeDiags *d, int line, int col, int len, const char *fmt, ...);
```

CMake targets `pe_core`, `pe_sym`, `pe_imgui`, `pe_tests`; option `PE_WARNINGS_AS_ERRORS`. Each unit test file adds its tests to `test_main.c`.

- [ ] **Step 1: Add submodules at these pins.** cimgui `5d7cc7e12de9a868bbecc00ce2ed74e58d266f1c` with its `imgui`; cimplot `1894cd216ae360e2423762cc52ea5e619abb7cec` with its `implot`; Unity `b6763fbd9cedfacaa89e2ad9fd00d615a234e355`; symengine tag `v0.16.1`.
- [ ] **Step 2: Write the failing test** `test_diag_counts_past_capacity`: add 25 messages, assert `n == 20`, `total == 25`, and `items[0].line` is the first line added. Also `test_diag_truncates_long_message`: a 500-character message ends in a NUL inside `msg`.
- [ ] **Step 3: Write the build.** Follow `~/code/Epicycles/CMakeLists.txt` for warnings, SDL3, cimgui and Emscripten options, and `~/code/Eqn/desktop/CMakeLists.txt:64-70` for ImPlot; also compile `cimplot.cpp` for its C API. Set `UNITY_INCLUDE_DOUBLE` for tests. SymEngine cache values, native and web: `INTEGER_CLASS=boostmp`, `USE_SYSTEM_BOOSTMP=no`, `BUILD_TESTS=OFF`, `BUILD_BENCHMARKS=OFF`, `BUILD_SHARED_LIBS=OFF`, `WITH_SYMENGINE_THREAD_SAFE=OFF`, C++17. All web targets compile and link with `-fwasm-exceptions`.

  The throwaway test used the full Boost tree. If the standalone headers fail with C++17, report it before choosing another route.
- [ ] **Step 4: Verify native.** `cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j && ctest --test-dir build --output-on-failure`. Expected: `pe.unit` passes.
- [ ] **Step 5: Verify WASM.** Build `pe_tests` with `emcmake cmake -B build-web` and `-sENVIRONMENT=node`; `node tests/wasm/run.mjs build-web/tests/unit/pe_tests.js` prints Unity's summary and exits nonzero on a failure.
- [ ] **Step 6: Verify the demo.** `make -B check` still passes.
- [ ] **Step 7: Commit** `build: add CMake project, dependencies and test harness`

### Task 2: Model language parser and direct evaluator

**Files:** Create `src/core/lang.{h,c}`, `tests/unit/test_lang.c`.

**Interfaces, produces:**

```c
typedef enum { PE_NUM, PE_NAME, PE_NEG, PE_ADD, PE_SUB, PE_MUL, PE_DIV, PE_POW,
               PE_EXP, PE_LOG, PE_LOG10, PE_SQRT, PE_SIN, PE_COS, PE_TAN, PE_TANH,
               PE_ABS, PE_MIN, PE_MAX, PE_IF, PE_LT, PE_LE, PE_GT, PE_GE } PeOp;
typedef struct { PeOp op; int a, b, c; double num; int name; int line, col, len; } PeNode;  /* -1 = no child */
typedef enum { PE_ST_EQUATION, PE_ST_FIXED, PE_ST_PER_RUN, PE_ST_OBJECTIVE } PeStatementKind;
typedef struct { PeStatementKind kind; int name; int node; int weight_name; int line, col, len; } PeStatement;
typedef struct PeProgram PeProgram;   /* nodes[], statements[], names[][64] with counts; fields public */
bool pe_parse(const char *src, size_t len, PeProgram *out, PeDiags *d);
void pe_program_free(PeProgram *p);
/* Lazy evaluation of the user's own tree. name_values is indexed by name id. On failure *bad_node is the cause. */
bool pe_direct_eval(const PeProgram *p, int node, const double *name_values, double *out, int *bad_node);
bool pe_name_valid(const char *s);    /* [A-Za-z][A-Za-z0-9_]*, under 64 bytes, not reserved */
```

Grammar: one statement per line; `#` starts a comment; `name = expr`; `fixed name = <expression without names>`; `per_run name[, name...]`; `objective least_squares [weights name]`. With no objective line, least squares is used. Comparisons are allowed only as the first argument of `if`.

- [ ] **Step 1: Write failing tests**

```c
/* helper value("expr") parses "y = expr" and evaluates it */
void test_lang_precedence(void) {
    TEST_ASSERT_EQUAL_DOUBLE(-4, value("-2^2"));
    TEST_ASSERT_EQUAL_DOUBLE(512, value("2^3^2"));
    TEST_ASSERT_EQUAL_DOUBLE(0.25, value("2^-2"));
    TEST_ASSERT_EQUAL_DOUBLE(7, value("1 + 2*3"));
    TEST_ASSERT_EQUAL_DOUBLE(1, value("8/4/2"));
    TEST_ASSERT_DOUBLE_WITHIN(1e-15, 1, value("log(exp(1))"));
    TEST_ASSERT_DOUBLE_WITHIN(1e-15, 3, value("log10(1000)"));
    TEST_ASSERT_EQUAL_DOUBLE(5, value("if(1 < 2, 5, log(-1))"));   /* inactive branch not evaluated */
}
/* helper error(src, line, col, "fragment") asserts the first message */
void test_lang_errors_have_positions(void) {
    error("y = a*(x + b", 1, 7, "unclosed");
    error("y = a + * x", 1, 9, "expected a value");
    error("a = 1\ny = foo(x)", 2, 5, "unknown function foo");
    error("y = exp(a, b)", 1, 5, "exp takes 1 argument");
    error("d(C)/dt = -k*C", 1, 1, "not supported yet");
    error("objective poisson", 1, 11, "not supported yet");
    error("y = 2 < 3", 1, 7, "only inside if");
    error("fixed k = a", 1, 11, "must be a number");
}
```

  Also: 128 nested parentheses parse and 129 fail with "nested too deeply"; `log(-1)`, `sqrt(-1)`, `1/0` and `(-2)^0.5` fail with `bad_node` at that operation; embedded NUL, 65,537 bytes and 4,097 nodes are errors; numbers accept `.5`, `1e-3` and refuse `0x10`, `1e999`. Errors on separate lines are all reported.
- [ ] **Step 2: Run** `ctest --test-dir build --output-on-failure`. Expected: build fails, `lang.h` missing.
- [ ] **Step 3: Implement** a precedence-climbing parser with a depth counter. Parse numbers without the locale.
- [ ] **Step 4: Run native and WASM tests.** Expected: pass.
- [ ] **Step 5: Commit** `feat: parse model equations with located errors`

### Task 3: Name roles and dependencies

**Files:** Create `src/core/model.{h,c}`, `tests/unit/test_model.c`.

**Interfaces, consumes** `PeProgram`. **Produces:**

```c
typedef enum { PE_INPUT, PE_PARAM, PE_PARAM_RUN, PE_FIXED, PE_EQUATION } PeRole;
typedef struct { char name[64]; PeRole role; int column; int slot; int node; double fixed; bool is_output; } PeSymbol;
/* slot: PE_INPUT -> input index; params -> local parameter index (shared and per-run share one list);
   PE_EQUATION -> equation index in dependency order. */
typedef struct { const PeProgram *prog; PeSymbol *sym; int nsym, ninput, nparam, neq, noutput; int weight_column; } PeModel;
bool pe_model_build(const PeProgram *p, const char *const *cols, int ncols, PeModel *out, PeDiags *errors, PeDiags *hints);
void pe_model_free(PeModel *m);
const PeSymbol *pe_model_find(const PeModel *m, const char *name);
```

Rules: an equation name matching a column is an output, and references to it elsewhere use the prediction, not the data. Other referenced names matching a column are inputs. `ncols == 0` is valid so a model can be checked before data is loaded.

- [ ] **Step 1: Write failing tests**
  - `test_model_roles`: for `y = A*exp(-k*x)+B`, `k = kr*exp(-E*(1/T-1/Tr))`, `fixed Tr = 300`, `per_run A` with columns `run,x,T,y,notes`: inputs `x,T`; parameters `A` (per run), `B`, `kr`, `E`; fixed `Tr` = 300; `y` is the only output; `k` precedes `y`; `notes` has no symbol.
  - `test_model_names_are_not_special`: the same model with every name changed gives identical roles and slots.
  - `test_model_errors`: `a = b` with `b = a` reports "circular" and names both; a duplicate equation names both lines; `fixed T` when `T` is a column; `per_run q` when `q` is unused; a missing weight column; each has the right line.
  - `test_model_case_hint` (Review Focus 3): model `y = a*temp` with columns `Temp,y` gives one hint: `temp is treated as a parameter. Did you mean column Temp?` Compare ignoring case and underscores.
- [ ] **Step 2: Run.** Expected: build fails.
- [ ] **Step 3: Implement.** Order equations with an iterative topological sort.
- [ ] **Step 4: Run native and WASM tests.** Expected: pass.
- [ ] **Step 5: Commit** `feat: work out inputs, parameters and outputs from a model`

### Task 4: Tape and SymEngine bridge

**Files:** Create `src/core/tape.{h,c}`, `src/sym/sym.{h,cpp}`, `tests/unit/test_tape.c`, `tests/unit/test_sym.c`.

**Interfaces, consumes** `PeModel`. **Produces:**

```c
typedef struct { uint8_t op; int a, b, c; } PeIns;
typedef struct { int nin, nconst, nins, nout; double *consts; PeIns *ins; int *out; } PeTape;
bool pe_tape_validate(const PeTape *t);     /* every operand refers to an earlier register */
int  pe_tape_nreg(const PeTape *t);
bool pe_tape_eval(const PeTape *t, const double *in, double *out, double *reg);  /* false if any output is not finite */
void pe_tape_free(PeTape *t);
/* in  = [inputs..., local parameters...]; fixed values become constants
   out = for each equation e: value, then d/dparam for every local parameter; row width 1 + nparam */
bool pe_sym_compile(const PeModel *m, PeTape *tape, char ***deriv_text, PeDiags *d); /* deriv_text[e*nparam + p], uses ^ */
void pe_sym_free_text(char **text, int n);
/* Compare tape and direct evaluator at a point; relative tolerance 1e-9, or absolute 1e-12 near zero */
bool pe_sym_crosscheck(const PeModel *m, const PeTape *t, const double *in, int *bad_eq);
```

- [ ] **Step 1: Write failing tape tests:** an instruction referring to itself, a later register or a negative index fails validation; an unselected `if` branch that is infinite does not fail evaluation, a selected one does.
- [ ] **Step 2: Write failing bridge tests**
  - `test_sym_known_derivatives`: `y = a*exp(-b*x)` at x=2, a=3, b=0.5 gives `3e^-1`, `e^-1`, `-6e^-1` within 1e-14.
  - `test_sym_zero_base_power` (Review Focus 1): `y = a*x^n` at x=0, a=2, n=1.5 gives value 0 and both derivatives exactly 0. Same for `(x/c)^n`.
  - `test_sym_branches`: derivatives of `abs`, `min`, `max` and `if` follow the active side at points on either side of the switch.
  - `test_sym_random_models`: 500 seeded random trees from every operator, depth 6 or less, 3 inputs and 4 parameters. Where value and central differences are finite and stable at two step sizes, derivatives agree within 1e-5 relative. Print the seed on failure and assert at least 200 models were compared.
  - `test_sym_no_exceptions_escape`: `y = a*sqrt(-1)` and `y = a/(2-2)` return false with a message.
- [ ] **Step 3: Run.** Expected: build fails.
- [ ] **Step 4: Implement.** Build SymEngine objects from the syntax tree; never call its parser. Whole numbers below 2^53 become exact integers, others `real_double`. Lower `abs`, `min` and `max` to `if`, and `if` to `Piecewise`. Share subexpressions by hashing instructions while emitting, not with SymEngine's `cse`, so this rule can be applied: a product containing `log(b)` and `b^e` emits one `POWLOG(b, e)` instruction, defined as 0 when `b == 0 && e > 0` and `pow(b,e)*log(b)` otherwise. Wrap every entry point in `try/catch (...)`.
- [ ] **Step 5: Run native and WASM tests.** Expected: pass.
- [ ] **Step 6: Commit** `feat: derive exact Jacobians with SymEngine`

### Task 5: CSV reader

**Files:** Create `src/core/csv.{h,c}`, `tests/unit/test_csv.c`, `tests/data/csv/`.

**Interfaces, produces:**

```c
typedef enum { PE_CELL_NUM, PE_CELL_BLANK, PE_CELL_TEXT, PE_CELL_BELOW, PE_CELL_ABOVE } PeCellKind;  /* <v and >v */
typedef struct { PeCellKind kind; double num; int text; } PeCell;      /* text: offset of original text in pool */
typedef struct { char delim; bool decimal_comma; bool first_row_is_data; } PeCsvOptions;   /* delim 0 = detect */
typedef struct {
    int ncol, nrow; char (*names)[64]; char (*original_names)[128]; PeCell *cells; int *row_line; char *pool;
    char delim; bool looks_headerless, has_decimal_commas; int dropped_cols, dropped_rows;
} PeRawTable;
bool pe_csv_read(const void *bytes, size_t len, const char *file, const PeCsvOptions *o, PeRawTable *out, PeDiags *d);
void pe_raw_free(PeRawTable *t);
bool pe_parse_number(const char *s, size_t len, bool decimal_comma, double *out);   /* whole cell, no locale */
```

- [ ] **Step 1: Write failing tests,** one named fixture each
  - **Accepted, same table:** comma, tab, semicolon; byte-order mark; CRLF; quoted fields with separators, doubled quotes and line breaks; blank lines; no final newline.
  - **Refused, with these message fragments:** `.xlsx`/`.ods` (starts `PK\3\4`) "spreadsheet file" and "save or export it as CSV"; UTF-16 "UTF-8"; NUL bytes "not a text file"; empty; header only "no data rows"; uneven rows listing each line; unclosed quote with its opening line; duplicate names; 10,001 rows; over 8 MB.
  - `test_csv_spreadsheet_leftovers` (Review Focus 2): `x,y,,\n1,2,,\n3,4,,\n,,,\n` gives 2 columns, 2 rows, `dropped_cols == 2`, `dropped_rows == 1`.
  - `test_csv_names`: `Temp (C)` becomes `Temp_C`; `exp` becomes `exp_`; `2nd` becomes `c_2nd`; a name with no usable letters becomes `col3` by position; names that collide only after adjustment get `_2`; originals are kept.
  - `test_csv_numbers`: accepts `1`, `-.5`, `+1e3`, spaces around; marks `12abc`, `0x10`, `NaN`, `inf`, `1e999`, `12.3.4` as text; `<1.0` is `PE_CELL_BELOW` with 1.0.
  - `test_csv_decimal_comma`: `x;y\n1,5;2,5` sets `has_decimal_commas`, stays text by default, and reads 1.5 and 2.5 with the option on.
  - `test_csv_survives_garbage`: 20,000 seeded mutations and truncations of the fixtures neither crash nor exceed limits. Run once with `-fsanitize=address,undefined`.
- [ ] **Step 2: Run.** Expected: build fails.
- [ ] **Step 3: Implement** a state-machine reader. Detect the separator as the one giving the most equal column counts over the first 20 records outside quotes; ties prefer comma.
- [ ] **Step 4: Run native, WASM and sanitizer builds.** Expected: pass.
- [ ] **Step 5: Commit** `feat: read CSV with located, fixable errors`

### Task 6: Data table and binding to a model

**Files:** Create `src/core/table.{h,c}`, `src/core/bind.{h,c}`, `tests/unit/test_table.c`, `tests/unit/test_bind.c`.

**Interfaces, consumes** `PeRawTable`, `PeModel`. **Produces:**

```c
typedef struct PeTable PeTable;       /* columns, cells, source file and line per row; fields public */
typedef struct { bool append; } PeImportOptions;
bool pe_table_import(PeTable *dst, const PeRawTable *files, const char *const *file_names, int nfiles,
                     const PeImportOptions *o, PeDiags *d);           /* on failure dst is unchanged */
bool pe_table_set_cell(PeTable *t, int row, int col, const char *text);
int  pe_table_add_row(PeTable *t);
bool pe_table_add_column(PeTable *t, const char *name);
void pe_table_free(PeTable *t);
typedef struct {
    int nrow, nobs, nrun, ninput; double *in;          /* nrow x ninput */
    int *row_run; char (*run_names)[64];
    int *obs_row, *obs_eq; double *obs_y, *obs_w;      /* one entry per measured value */
    int *skipped;                                      /* blank measurements, per equation */
} PeDataset;
bool pe_bind(const PeModel *m, const PeTable *t, PeDataset *out, PeDiags *d);
void pe_dataset_free(PeDataset *s);
```

- [ ] **Step 1: Write failing tests**
  - Importing `trial1.csv` and `trial2.csv` without `run` gives runs `trial1` and `trial2`. With a `run` column, its labels are kept, numeric or text. Two files that share a base name get distinct runs.
  - Append with different columns is refused, naming the difference; appending past 10,000 rows is refused. After any refusal the table is byte-for-byte unchanged.
  - Bind errors list file, line, column and text: `trial2.csv line 14, column y: "12.3.4" is not a number`. The same bad text in an unused `notes` column binds.
  - Blank input, blank `run` and nonpositive weight block; a blank measurement is skipped and counted; no matching output says `No column matches an equation. Columns: ... Equations: ...`.
  - A censored cell in an output blocks with "values beyond a limit are not supported yet".
  - 25 bad cells: 20 messages, `total == 25`.
- [ ] **Step 2: Run.** Expected: build fails.
- [ ] **Step 3: Implement.** Import builds a new table and swaps it in only on success.
- [ ] **Step 4: Run native and WASM tests.** Expected: pass.
- [ ] **Step 5: Commit** `feat: combine data files and match them to a model`

### Task 7: Least-squares fitting

**Files:** Create `src/core/linalg.{h,c}`, `src/core/fit.{h,c}`, `tests/unit/test_linalg.c`, `tests/unit/test_fit.c`, `tests/unit/test_nist.c`, `tests/data/nist/`.

**Interfaces, consumes** `PeModel`, `PeTape`, `PeDataset`. **Produces:**

```c
typedef struct { const PeModel *m; const PeTape *t; const PeDataset *s; } PeProblem;
/* Free vector: shared parameters in slot order, then each per-run parameter for run 0..nrun-1 */
int  pe_problem_nfree(const PeProblem *p);
int  pe_problem_free_index(const PeProblem *p, int slot, int run);
void pe_problem_free_name(const PeProblem *p, int i, char *buf, size_t cap);      /* "k" or "A [run1]" */
bool pe_predict(const PeProblem *p, const double *free, double *yhat, double *jac, double *work, int *bad_obs);
size_t pe_predict_work(const PeProblem *p);
typedef enum { PE_FIT_RUNNING, PE_FIT_CONVERGED, PE_FIT_MAX_ITER, PE_FIT_NO_PROGRESS, PE_FIT_DOMAIN,
               PE_FIT_RANK_DEFICIENT, PE_FIT_CANCELLED } PeFitStatus;
typedef struct { int max_iter; int starts; uint64_t seed; } PeFitOptions;   /* defaults 200, 1, 1 */
typedef struct PeFit PeFit;
PeFit *pe_fit_begin(const PeProblem *p, const double *start, const double *lo, const double *hi,
                    const PeFitOptions *o, PeDiags *d);
PeFitStatus pe_fit_step(PeFit *f, int iterations);
void pe_fit_cancel(PeFit *f);
const double *pe_fit_params(const PeFit *f);
double pe_fit_sse(const PeFit *f);            /* weighted */
int  pe_fit_iterations(const PeFit *f);
int  pe_fit_bad_obs(const PeFit *f);
void pe_fit_free(PeFit *f);
/* linalg */
bool pe_qr_solve(double *A, int m, int n, double *b, double *x);           /* Householder, column pivoting */
void pe_svd(double *A, int m, int n, double *s, double *V);                /* one-sided Jacobi, s descending */
```

- [ ] **Step 1: Write failing linear algebra tests:** QR solves a 6x3 system with known answer to 1e-12; SVD of a matrix built from chosen singular values `1, 1e-6, 1e-12` recovers each within 1e-14 absolute.
- [ ] **Step 2: Write failing fit tests**
  - Line through (0,1), (1,3), (2,5): a=2, b=1 within 1e-10, SSE below 1e-18.
  - `y = a*exp(-k*(x-x0)) + b` with `x0` fixed at 0 on (0,5), (1,3), (2,2), (3,1.5): a=4, b=1, k=ln 2 within 1e-8. The data and values come from backlog item PE-001.
  - Per-run parameters: three runs with their own `A` and a shared `k`, noise-free, recovered to 1e-8; the Jacobian is zero for other runs' `A`.
  - Weights: duplicating a row equals giving it weight 2, within 1e-10.
  - Bounds: when the optimum is outside, the result sits exactly on the bound. A start outside its bounds, `lo > hi`, or a missing (NaN) start is refused by name.
  - `test_fit_zero_start_and_scale` (Review Focus 5): `y = a*exp(-b*x)` from a=0; and parameters of true size 1e-10 and 1e10; both within 1e-6 relative.
  - `log(a - x)` from a start where `a < x` ends `PE_FIT_DOMAIN` with the right observation.
  - Constant `y` data, and fewer observations than parameters, never report converged with a hidden problem: the second ends `PE_FIT_RANK_DEFICIENT`.
  - `y = a*b*x` ends `PE_FIT_RANK_DEFICIENT`.
  - Stepping 1 iteration at a time equals stepping 200, bit for bit. Multi-start with one seed is repeatable.
- [ ] **Step 3: Write failing NIST tests.** Download from NIST's StRD nonlinear regression pages, keep the original files, and record URLs in `tests/data/nist/README.md`. From Start 1: Misra1a, DanWood, Kirby2, ENSO. From Start 2: Hahn1, Rat42, Thurber, MGH09, BoxBOD, Eckerle4. Parameters and residual sum of squares match certified values within 1e-6 relative. Each model is typed in the app's own language.
- [ ] **Step 4: Run.** Expected: build fails.
- [ ] **Step 5: Implement** Levenberg-Marquardt: scale columns by the largest norm seen so far; solve the augmented system with QR; accept on gain ratio above 1e-4; freeze a parameter at its bound when the gradient points outward and clip steps to bounds. A trial point with a domain failure is a rejected step; only a failing start ends in `PE_FIT_DOMAIN`. Converged when the relative SSE change and scaled step are both below 1e-12, the scaled gradient is below 1e-10, or SSE is at rounding level. On convergence, compute rank from the SVD of the column-scaled Jacobian; ratios below 1e-10 give `PE_FIT_RANK_DEFICIENT`. Multi-start needs finite bounds on every parameter.
- [ ] **Step 6: Run native and WASM tests.** Expected: pass. If a NIST problem misses tolerance, report the achieved error; do not loosen the tolerance silently.
- [ ] **Step 7: Commit** `feat: fit models by bounded least squares`

### Task 8: Identifiability, intervals and sensitivities

**Files:** Create `src/core/stats.{h,c}`, `tests/unit/test_stats.c`, `tests/unit/slow_coverage.c`.

**Interfaces, consumes** `PeProblem`, fitted parameters. **Produces:**

```c
double pe_t_quantile(double p, double df);
typedef struct {
    int nfree, nobs, rank; double df, s2, cond;
    double *se, *lo, *hi, *cov, *corr;        /* NULL when intervals_ok is false */
    bool intervals_ok; char why_not[240];
} PeStats;
bool pe_stats_build(const PeProblem *p, const double *free, const double *lo, const double *hi,
                    double sse, double level, PeStats *out, PeDiags *warnings);
void pe_stats_free(PeStats *s);
typedef struct { int eq, input, run; const double *held; double from, to; int n; } PeBandRequest;  /* held: all inputs */
/* Any output pointer may be NULL. sens is n x nfree holding p*dy/dp. Prediction bands only for outputs. */
bool pe_band(const PeProblem *p, const double *free, const PeStats *s, double level, const PeBandRequest *r,
             double *x, double *y, double *ci, double *pi, double *sens);
```

- [ ] **Step 1: Write failing tests**
  - `pe_t_quantile(0.975, df)`: 12.7062047362 at 1, 2.2281388520 at 10, 2.0422724563 at 30, within 1e-8.
  - Straight-line data: standard errors, confidence and prediction half-widths match the textbook closed forms, computed in the test, within 1e-10 relative. Include unequal weights.
  - NIST standard deviations match certified values within 1e-5 relative for the Task 7 problems.
  - `y = a*b*x`: `intervals_ok` false and the warning names `a` and `b`, not other parameters. A parameter with no effect is reported as such.
  - Estimate at a bound, or `df == 0`: no intervals, and `why_not` says which.
  - Condition number above 1e6 gives a warning naming the pair with the largest correlation.
  - Sensitivities match central differences within 1e-6 relative.
- [ ] **Step 2: Write the slow coverage check:** 2,000 seeded data sets each for a line and an exponential decay, 30 points with normal noise. Coverage of 95% confidence and prediction intervals lies within 0.935 to 0.965. CTest label `slow`, split into two tests so they run in parallel.
- [ ] **Step 3: Run.** Expected: build fails.
- [ ] **Step 4: Implement.** Covariance comes from the SVD of the column-scaled weighted Jacobian. Name the parameters whose component in a null direction exceeds 0.1. Prediction bands assume weight 1; expose that in the label when weights are used.
- [ ] **Step 5: Run native and WASM tests, and `ctest --test-dir build -L slow -j2`.** Expected: pass.
- [ ] **Step 6: Commit** `feat: report intervals, sensitivities and unidentifiable parameters`

### Task 9: Headless session and examples

**Files:** Create `src/session.{h,c}`, `examples/{exponential-decay,michaelis-menten,arrhenius,heat-inactivation}/`, `tests/unit/test_session.c`, `tests/unit/test_examples.c`.

**Interfaces, consumes** everything above. **Produces:**

```c
typedef struct PeSession PeSession;
PeSession *pe_session_new(void);
void pe_session_free(PeSession *s);
void pe_session_set_text(PeSession *s, const char *text);
bool pe_session_import(PeSession *s, const PeRawTable *files, const char *const *names, int n, const PeImportOptions *o, PeDiags *d);
bool pe_session_edit_cell(PeSession *s, int row, int col, const char *text);
int  pe_session_add_row(PeSession *s);
bool pe_session_add_column(PeSession *s, const char *name);
void pe_session_set_level(PeSession *s, double level);                /* default 0.95; recomputes intervals only */
int  pe_session_nparam(const PeSession *s);                           /* rows of the parameter table */
typedef struct { char name[64]; bool per_run; double start, lo, hi; } PeParamRow;   /* start NaN = not set */
PeParamRow *pe_session_param(PeSession *s, int i);                    /* call pe_session_params_changed after editing */
void pe_session_params_changed(PeSession *s, bool bounds_changed);
bool pe_session_can_fit(const PeSession *s, const char **why_not);
bool pe_session_fit(PeSession *s, const PeFitOptions *o);
void pe_session_tick(PeSession *s, double budget_ms);                 /* advances a running fit */
void pe_session_cancel(PeSession *s);
/* Read-only views; result is NULL unless it belongs to the current model and data */
typedef struct { const PeModel *model; const PeTable *table; const PeDataset *data; const PeDiags *errors, *hints;
                 PeFitStatus fit_status; double level; const double *params; const PeStats *stats; char *const *deriv_text; } PeView;
void pe_session_view(const PeSession *s, PeView *v);
bool pe_session_load_example(PeSession *s, int i);
int  pe_example_count(void);  const char *pe_example_title(int i);
char *pe_session_results_csv(const PeSession *s);                     /* caller frees; NULL without results */
char *pe_session_template_csv(const PeSession *s);                    /* caller frees */
```

- [ ] **Step 1: Write failing session tests**
  - Starts and bounds survive edits by name, including removing a parameter and adding it back.
  - A parameter without a start blocks fitting with `Give k a start value`.
  - A misspelled parameter appears as a new row without a start, and the fit is blocked.
  - `test_session_edit_during_fit` (Review Focus 4): begin a fit, tick once, change the text; status is `PE_FIT_CANCELLED` and `params` is NULL. Same for a cell edit and an import.
  - Good fit, then a failing one: old params, stats and bands are gone. A refused import keeps them.
  - A tape cross-check mismatch, injected through a test hook, blocks the fit.
  - Changing the level from 0.95 to 0.90 narrows intervals and leaves estimates unchanged.
  - The template for `y = a*x + b*z` is `x,z,y` plus two example rows, and imports cleanly. It gains `run` when `per_run` is used. With no model it is `x,y`.
  - Results CSV holds name, run, estimate, standard error, lower, upper, status and level.
- [ ] **Step 2: Write example files and failing tests.** Every `data.csv` starts from stated true values in `examples/README.md`, with fixed-seed noise, and titles say "synthetic data". Each example loads, fits to `PE_FIT_CONVERGED`, and its noise-free version recovers the true values within 1e-6 relative. Heat inactivation uses constant-temperature runs only, since censored values and changing temperature come later.
- [ ] **Step 3: Write the genericity guard:** a CTest script that fails if `src/` contains any name used as a parameter, sub-equation or title in `examples/` and longer than 3 characters.
- [ ] **Step 4: Run.** Expected: build fails.
- [ ] **Step 5: Implement,** embedding examples with `pe_embed_file`.
- [ ] **Step 6: Run native and WASM tests.** Expected: pass.
- [ ] **Step 7: Commit** `feat: add session state and generic examples`

### Task 10: App window, editor and status

**Files:** Create `src/main.c`, `src/ui/{app,editor,theme}.{h,c}`, `src/platform/files.{h,c}`, `web/shell.html`, `tests/unit/test_highlight.c`.

**Interfaces, consumes** `PeSession`. **Produces:**

```c
typedef struct { int start, len; int style; } PeSpan;           /* keyword, function, number, comment, name by role */
int  pe_highlight(const char *src, const PeModel *m, PeSpan *out, int cap);
bool pe_editor_draw(PeSession *s);                              /* true when the text changed */
void pe_editor_jump(int line, int col);
void pe_files_open(void);                                       /* results arrive through pe_app_file */
void pe_files_save(const char *name, const char *text);
void pe_app_file(const char *name, const void *bytes, size_t len);
void pe_app_pasted_text(const char *utf8);
```

- [ ] **Step 1: Write failing highlighter tests:** spans never overlap, stay in order and inside the text, including for invalid UTF-8 and unfinished lines.
- [ ] **Step 2: Implement the window** from Epicycles' `src/main.c` and `app.c` pattern: resizable canvas, high-DPI scaling, the spec's section 8 layout with draggable splitters, minimum 1024x700. Redraw only on input, animation or a running fit.
- [ ] **Step 3: Implement the editor:** `igInputTextMultiline` with transparent text and coloured spans drawn over it, using the scroll position from `igGetInputTextState`. Underline errors; show the message on hover. Check the model 250 ms after typing stops. If the overlay drifts from the caret on wide lines, turn off colouring and keep underlines, and report it.
- [ ] **Step 4: Implement the status pane:** model check, parameter names, hints, fit progress, iterations and end reason in plain words. Clicking a located message jumps to it. A Fit button, or Cancel while running; a disabled Fit button shows `why_not`.
- [ ] **Step 5: Implement copy and paste on the web.** SDL's web clipboard is private to the page, so `web/shell.html` handles `paste` and passes text to `pe_app_pasted_text`; it goes to the editor or text field if one is active, otherwise to data import. Copy and cut call `navigator.clipboard.writeText`, falling back as Epicycles does.
- [ ] **Step 6: Verify in a browser.** Serve `build-web`; type a model with an error, click the message, fix it, copy the text out and paste it back. Repeat natively. Record screenshots in the task report.
- [ ] **Step 7: Commit** `feat: add model editor and status panes`

### Task 11: Data pane, import preview and help

**Files:** Create `src/ui/{data_pane,help}.{h,c}`, `help/data-format.md`, `help/model-language.md`, `tests/unit/test_help.c`. Modify `src/ui/app.c`, `web/shell.html`.

**Interfaces, consumes** `pe_csv_read`, `pe_session_import`, `pe_session_template_csv`. **Produces:**

```c
void pe_data_pane_draw(PeSession *s);
void pe_import_offer(const char *const *names, const void *const *bytes, const size_t *lens, int n);  /* opens preview */
void pe_help_open(const char *topic);      /* anchor in help/*.md */
void pe_help_draw(void);
```

Help format: Markdown headings, paragraphs, bullet lists and fenced blocks tagged `csv valid`, `csv invalid`, `model valid` or `model invalid`. Headings are the link anchors.

- [ ] **Step 1: Write failing help tests**
  - Every fenced block runs through the real reader and importer, or parser: valid blocks succeed, invalid blocks fail.
  - `data-format.md` has these anchors, each with a valid and an invalid example where one can exist: `header-row`, `one-row-per-observation`, `run`, `numbers`, `decimal-commas`, `blanks`, `limits`, `spreadsheets`, `several-files`.
  - `model-language.md` covers equations, sub-equations, `fixed`, `per_run`, weights, every operator and every function, with the table of functions compared against the parser's list.
  - Every import and binding message has a help anchor, and that anchor exists.
  - Help does not mention likelihoods, ODEs or time-varying inputs.
- [ ] **Step 2: Write the help pages** in plain language for a first-time user: what to do first, then the rule, then the examples.
- [ ] **Step 3: Implement the empty state,** with this copy:

  > **Load your data**
  > Use one row per observation, with column names in the first row. Names in your model match these column names.
  > *(the generic example table from `pe_session_template_csv`)*
  > Drop CSV files here, open them, paste cells from a spreadsheet, or type into a new table.

  Buttons: Open data, New table, Save template, Data format, Examples.
- [ ] **Step 4: Implement the preview:** file list, first 20 rows, separator, original and adjusted names, dropped blank columns and rows, runs that will be created, and problem cells highlighted. Controls: separator, decimal comma, "first row is data" with name boxes, and Replace or Add when data exists. Import is disabled while errors remain. Each problem shows what is wrong, where, how to fix it, and a Help link. Cancel changes nothing.
- [ ] **Step 5: Implement the table:** `igBeginTable` with a list clipper, editable cells, Add row and Add column. Each header shows its role: input, measured, run or not used. Bad cells are outlined, skipped blanks are counted, and clicking a binding message scrolls to the cell.
- [ ] **Step 6: Connect every route:** native dialog and drop, web picker with `multiple` and `accept=".csv,.tsv,.txt"`, web drop, and paste. Refuse files above 8 MB before reading them.
- [ ] **Step 7: Verify in a browser:** each route once; an `.xlsx`; uneven rows; decimal commas; two files at once; cancel; and a 10,000-row file, which must scroll smoothly.
- [ ] **Step 8: Commit** `feat: import data with preview and built-in guidance`

### Task 12: Parameters, plots and results

**Files:** Create `src/ui/{params_pane,plots}.{h,c}`, `src/core/plotdata.{h,c}`, `tests/unit/test_plotdata.c`.

**Interfaces, consumes** `PeView`, `pe_band`. **Produces:**

```c
void pe_params_pane_draw(PeSession *s);
void pe_plots_draw(PeSession *s);
/* Curves for one equation against one input: one series per run and combination of other input values, at most 12 */
typedef struct { int run; double held[16]; char label[96]; } PeSeries;
int pe_plot_series(const PeDataset *d, const PeModel *m, int eq, int input, PeSeries *out, int cap, int *total);
```

- [ ] **Step 1: Write failing tests** for `pe_plot_series`: one input gives one series; three temperatures in one run give three; 20 combinations return 12 with `total == 20`; labels name only the inputs that differ.
- [ ] **Step 2: Implement the parameter table:** start, lower, upper, estimate, standard error, 95% interval. Per-run parameters have one start and expand to one estimate per run. Missing starts are highlighted. When intervals are unavailable, show the reason in their place. Button: Use estimates as starts.
- [ ] **Step 3: Implement plot tabs:** Fit (data, curve, confidence and prediction bands, with a choice of output, x axis and confidence level), Equations (any sub-equation with its band), Residuals (against each input and prediction, with a zero line), Sensitivity (`p*dy/dp`, one curve per parameter) and Derivatives (symbolic text). Label bands "pointwise". Say so when only 12 series are shown. With no current result, show data only.
- [ ] **Step 4: Implement Save results** through `pe_files_save`.
- [ ] **Step 5: Verify in a browser** with all four examples; then a rank-deficient model, a domain failure and recovery, checking that old curves disappear.
- [ ] **Step 6: Commit** `feat: show estimates, bands, residuals and sensitivities`

### Task 13: Acceptance, CI and documentation

**Files:** Modify `AGENTS.md`, `README.md`, `docs/BACKLOG.md`, `docs/START_HERE.md`, `.github/workflows/check.yml`. Create `docs/third-party.md`.

- [ ] **Step 1: Run every check fresh,** independent ones in parallel: native tests, WASM tests, slow tests, sanitizer build, `make -B check`.
- [ ] **Step 2: Do the acceptance run in a real browser,** in one Chromium and one Firefox session: fit all four examples; type a new model from scratch and import its CSV; fit `y = a*b*x` and read the diagnosis; prepare a valid file using only the in-app help. Record screenshots, load time and compressed download size.
- [ ] **Step 3: Update `AGENTS.md`:** replace the HTML, SVG and C-only boundaries with the new units and the C++ exception for `src/sym`; keep the numerical, privacy and workflow rules; add the genericity rule. Keep the demo's rules until it is removed.
- [ ] **Step 4: Rewrite `docs/BACKLOG.md`** around stages 1 to 4, mapping PE-001 to PE-007. Update the README with build steps, limits and what is not supported yet. Record versions and licences in `docs/third-party.md`.
- [ ] **Step 5: Add CI jobs** for native and WASM tests alongside the existing one, caching the SymEngine build by its version and flags.
- [ ] **Step 6: Commit** `docs: describe the generic estimation app`
- [ ] **Step 7: Ask Quincy** to accept stage 1 and decide whether to remove the old demo. Do not remove it here.
