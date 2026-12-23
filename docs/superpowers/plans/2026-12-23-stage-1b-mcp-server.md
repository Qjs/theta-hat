# Stage 1b: MCP Server Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** An AI agent can send a model and data to a local server and get back checked numbers, clear warnings and a graph, from the same engine as the app.

**Architecture:** A C layer, `src/engine`, wraps the existing session in a few plain functions and writes results as JSON. It is built as a WASM module without file or network access. A small Node program speaks MCP on standard input and output, reads files from allowed folders, and runs each call in a fresh worker. Graphs come from the app's own drawing code, rasterized on the CPU.

**Tech Stack:** C99 engine layer, C17 drawing, Emscripten 5.0.0, Node 22 or newer (standard library only), Unity and `node:test`; `@modelcontextprotocol/client` in tests only.

**Spec:** `docs/superpowers/specs/2026-12-23-parameter-estimation-design.md`, section 8a.

## Global Constraints

- Everything in the stage 1 plan's Global Constraints still holds: generic only, C99 core, double precision, no fast-math, located errors, limits enforced and never by truncation, the old demo untouched and passing.
- The server has no runtime npm dependency, opens no socket, writes no file and starts no other program.
- Standard output carries only MCP messages, one per line. Logs go to standard error and never contain data values.
- Files are read only inside folders given with `--allow`. Without that option every path is refused.
- Same model and data give the same numbers as the app. No separate numerical code: the server adds none.
- Protocol revisions: `2026-07-28`, `2025-11-25`, `2025-06-18`.
- Defaults: 60 s per call (`--timeout SECONDS`, 1 to 600), 2 calls at once and 16 waiting, 512 MB of memory per call, 64 MB per message, 8 MB per file.
- Commits are local, on `feat/stage-1b-mcp-server`. Never push. No attribution lines.

## Review Focus

1. **The agent drops a warning:** an unconverged, unidentifiable or bounded fit must say so in the first line of text and carry no interval anywhere, structured part included. Task 3.
2. **Paths that escape:** `..`, symbolic links, a folder named `data-private` beside an allowed `data`, devices and named pipes. All refused, and none may hang the server. Task 5.
3. **A misspelt parameter in `parameters`** (`Vmx` for `Vmax`): refused with the names the model has, never ignored. Task 3.
4. **A call that runs too long or is cancelled:** it stops, the next call works, and no late answer is sent. Task 6.
5. **Decimal commas or a missing header in an agent's CSV:** the note a person would see in the import preview is returned as a warning. Task 3.

## File Structure

| Path | Responsibility |
|---|---|
| `src/engine/json.{h,c}` | Write JSON into a growing buffer |
| `src/engine/engine.{h,c}` | The functions Node calls: load, check, fit, predict |
| `src/plot/chart.{h,c}` | Work out and draw one chart; used by the app and the server |
| `src/plot/raster.{h,c}` | Draw data to RGBA pixels on the CPU |
| `src/plot/image.{h,c}` | A chart as pixels, without a window |
| `mcp/server.mjs` | Command line, message loop, limits |
| `mcp/protocol.mjs` | MCP messages for both protocol generations |
| `mcp/tools.mjs` | Tool definitions, argument checks, readable text |
| `mcp/files.mjs` | Allowed folders |
| `mcp/worker.mjs`, `mcp/png.mjs` | One call in the engine; pixels to PNG |
| `tests/unit/test_{json,engine,raster,image}.c`, `tests/mcp/*.test.mjs` | Tests |

The build puts a complete copy in `build-web/mcp/`, which can be moved anywhere.

---

### Task 1: Close two silent misreadings

An agent sees no import preview, so a wrongly read number would pass unnoticed.

**Files:** Modify `src/core/csv.c`, `src/core/number.c`, `help/data-format.md`, `docs/BACKLOG.md`. Test: `tests/unit/test_csv.c`, `tests/unit/test_lang.c`.

- [ ] **Step 1: Failing tests.** `x,y\n"1"2,3\n` is refused with a message containing `line 2` and `after the closing quote`. The number `1e-400` is refused in a CSV cell (kind `PE_CELL_TEXT`) and in a model (message containing `too small`). `0`, `0.0`, `0e-400` and `5e-324` are still accepted.
- [ ] **Step 2: Run** `ctest --test-dir build -R pe.unit --output-on-failure`. Expected: only these fail.
- [ ] **Step 3: Implement.** `pe_parse_number` refuses a zero result when the digits hold a nonzero one. The CSV reader accepts only a separator, a line end or spaces after a closing quote. Update the help and remove both items from the backlog.
- [ ] **Step 4: Run native, sanitized and WASM tests.** Expected: PASS.
- [ ] **Step 5: Commit** `fix: refuse numbers that would be misread`

### Task 2: JSON writer

**Files:** Create `src/engine/json.{h,c}`, `tests/unit/test_json.c`. Modify `CMakeLists.txt` (library `pe_engine`, C99).

**Interfaces:** Produces:

```c
typedef struct { char *s; size_t n, cap; bool failed; bool comma; } PeJson; /* start from {0} */
void pe_json_open(PeJson *j, const char *key, char bracket);  /* '{' or '['; key NULL inside arrays */
void pe_json_close(PeJson *j, char bracket);
void pe_json_str(PeJson *j, const char *key, const char *value);
void pe_json_num(PeJson *j, const char *key, double value);   /* %.17g; null when not finite */
void pe_json_int(PeJson *j, const char *key, long value);
void pe_json_bool(PeJson *j, const char *key, bool value);
```

- [ ] **Step 1: Failing tests.** An object with every kind of value equals an exact expected string. `"a\"b\\c\n\x01"` becomes `"a\"b\\c\\n\\u0001"`, UTF-8 passes unchanged, NaN and infinities become `null`, and `0.1` reads back exactly.
- [ ] **Step 2: Run.** Expected: FAIL, no such file. **Step 3: Implement.** Out of memory sets `failed` and later calls do nothing. **Step 4: Run all three builds.** Expected: PASS.
- [ ] **Step 5: Commit** `feat: add JSON output for the engine`

### Task 3: Engine functions

**Files:** Create `src/engine/engine.{h,c}`, `tests/unit/test_engine.c`. The existing `pe.generic` test already covers the new folder.

**Interfaces:**
- Consumes: `PeSession`, `PeImport`, `pe_band` (one point: `n = 1`; no input: `input = -1`), `PeStats.corr`.
- Produces:

```c
typedef struct PeEngine PeEngine;
PeEngine *pe_engine_new(void);
void pe_engine_free(PeEngine *e);
void pe_engine_model(PeEngine *e, const char *text);
/* delim 0 detects. Call for each file, then pe_engine_load once. */
void pe_engine_file(PeEngine *e, const char *name, const void *bytes, size_t len);
bool pe_engine_load(PeEngine *e, char delim, bool decimal_comma, bool first_row_is_data);
bool pe_engine_param(PeEngine *e, const char *name, double start, double lo, double hi); /* false: unknown name */
bool pe_engine_fit(PeEngine *e, double level, int starts, double seed); /* false: it could not begin */
bool pe_engine_point(PeEngine *e, const char *run);                     /* add a prediction point; run may be NULL */
bool pe_engine_point_value(PeEngine *e, const char *input, double value);
const char *pe_engine_check_json(PeEngine *e);   /* borrowed until the next call; NULL without memory */
const char *pe_engine_fit_json(PeEngine *e);
const char *pe_engine_predict_json(PeEngine *e);
const char *pe_engine_help(const char *topic);   /* "data-format" or "model-language", else NULL */
const char *pe_engine_version(void);
```

Every JSON result has `ok`, `errors` and `warnings`; an entry has `message`, and `line`, `column`, `help` where known. `check` adds `inputs`, `outputs`, `sub_equations`, `fixed`, `parameters` (name, per_run, start, lower, upper), `ready`, `why_not`, and `data`: rows, runs, skipped measurements, and per column its role, count, blanks, minimum and maximum. `fit` adds `status` (`converged`, `not_determined`, `not_converged`, `failed`), `summary`, `estimates` (name, run, value, and standard_error, lower, upper only when intervals are sound), `sum_of_squares`, `degrees_of_freedom`, `residual_sd`, `correlation`, `level`, `starts`, `seed`, `iterations`, `engine_version`. `predict` adds `predictions`: the inputs, run, and for every equation its value, confidence and prediction limits.

- [ ] **Step 1: Failing tests** for the results:
  - For each bundled example, estimates and limits equal `pe_session_view` of the app's own fit exactly.
  - `y = a*b*x`: `status` is `not_determined`, `warnings[0].message` names a and b, and the text `standard_error` does not occur.
  - `y = a*(1 - exp(-k*x))` from a = 1, k = 100, which stalls: `not_converged`, again without `standard_error`.
  - An estimate at a bound: no limits, and the warning names it.
  - Numbers with a decimal comma, a first row that looks like data, and dropped empty rows each give a warning.
  - `pe_engine_param(e, "Vmx", ...)` returns false; the error lists the model's parameters.
  - An error on line 2 of a model has `"line":2`.
- [ ] **Step 2: Failing tests** for prediction: at each data row the value equals the fitted value within 1e-12 relative. For a straight line the limits equal the textbook formula within 1e-9. A missing input, an unknown input, an unknown run, and a per-run model without a run are each refused by name. Prediction limits appear only for measured equations, and with weights a warning says they are for weight 1. After an unsound fit there are values but no limits.
- [ ] **Step 3: Run.** Expected: FAIL. **Step 4: Implement** on top of the session, with no arithmetic of its own beyond `half-width` to `limit`. **Step 5: Run all three builds.** Expected: PASS.
- [ ] **Step 6: Commit** `feat: expose the engine without a window`

### Task 4: Charts without a window

The riskiest task: Dear ImGui must draw with no GPU. If the rasterizer cannot match the app closely, stop and report before going on.

**Files:** Create `src/plot/{chart,raster,image}.{h,c}`, `tests/unit/test_raster.c`, `tests/unit/test_image.c`. Modify `src/ui/plots.c` (keep the choices, move the drawing), `src/ui/theme.{h,c}` (colours and fonts usable by both), `CMakeLists.txt`.

**Interfaces:** Produces:

```c
typedef enum { PE_CHART_FIT, PE_CHART_EQUATION, PE_CHART_RESIDUALS, PE_CHART_SENSITIVITY } PeChartKind;
typedef struct { PeChartKind kind; int eq, input, series; bool ci, pi; } PeChart; /* input -1: predicted value */
bool pe_chart_prepare(const PeView *v, const PeChart *c);  /* cached by view version */
void pe_chart_draw(const PeView *v, const PeChart *c, float height, bool interactive);
/* RGBA, 4 bytes per pixel, caller frees. NULL with a message on failure. */
unsigned char *pe_image_chart(const PeView *v, const PeChart *c, int width, int height, bool dark, PeDiags *d);
void pe_raster(const ImDrawData *data, unsigned char *rgba, int width, int height);
```

- [ ] **Step 1: Failing raster tests.** A filled rectangle covers exactly its pixels. Two triangles sharing an edge cover each pixel once, checked with half-transparent colour. Clipping is respected. A textured quad reproduces its texels. Coordinates outside the image, NaN and empty draw lists touch no memory outside it (sanitized build).
- [ ] **Step 2: Implement `pe_raster`:** triangles with vertex colour times texture, source-over blending, top-left fill rule. Run. Expected: PASS.
- [ ] **Step 3: Split `plots.c`** without changing the app. Check: screenshots of every tab for all four examples before and after differ in no pixel.
- [ ] **Step 4: Failing image tests.** Each example and chart kind gives an 800 x 500 image. The pixel at the plotted position of a known point has the series colour. Two calls give identical bytes. Light and dark differ. Sizes outside 200 to 2000 are refused.
- [ ] **Step 5: Implement `pe_image_chart`** with its own Dear ImGui context, embedded fonts and the texture request interface of Dear ImGui 1.92 and later. Run all three builds. Expected: PASS. Look at the images beside the app's.
- [ ] **Step 6: Commit** `feat: draw charts without a window`

### Task 5: Engine module and file access

**Files:** Create `mcp/{worker,png,files}.mjs`, `tests/mcp/{engine,files,png}.test.mjs`. Modify `CMakeLists.txt`: target `pe-engine` (`-sENVIRONMENT=node -sMODULARIZE=1 -sEXPORT_ES6=1 -sFILESYSTEM=0 -sMAXIMUM_MEMORY=512MB`), copied with `mcp/` and the licence texts to `build-web/mcp/`; test `pe.mcp` runs `node --test`.

**Interfaces:** Produces:

```js
export function encodePng(rgba, width, height)            // png.mjs: Buffer
export async function readAllowed(path, folders)          // files.mjs: {name, bytes}; throws Refused with a plain message
// worker.mjs: receives {tool, args, files}, posts {result} or {failure}
```

- [ ] **Step 1: Failing file tests,** each in a temporary folder: a plain file and one in a subfolder are read; refused are `..`, an absolute path elsewhere, a link leading out, `data-private` beside allowed `data`, a folder, a named pipe (within 1 s), a file over 8 MB, a missing file, and any path when no folder is allowed. A link leading to another allowed file works. Relative paths are taken from the first allowed folder. A refusal does not reveal whether a file outside exists.
- [ ] **Step 2: Implement:** resolve the real path, check it against the real allowed folders by path segment, open without following links or blocking, confirm a regular file, then read at most the limit.
- [ ] **Step 3: Failing engine and PNG tests.** A 3 x 2 image decodes to the same pixels using `node:zlib` and checked CRCs. The module fits `y = a*x + b` to a = 2, b = 1 within 1e-8. It imports no file or network function.
- [ ] **Step 4: Implement, run** `ctest --test-dir build-web --output-on-failure`. Expected: PASS.
- [ ] **Step 5: Commit** `feat: load the engine in Node and read allowed files`

### Task 6: Protocol and message loop

**Files:** Create `mcp/{server,protocol}.mjs`, `tests/mcp/protocol.test.mjs`.

**Interfaces:** Produces `createProtocol({tools, call, send, info, instructions})` returning `{receive(line), close()}`; `call(name, args, signal)` resolves to `{content, structuredContent, isError}`.

- [ ] **Step 1: Failing tests** with exact messages:
  - New style: `server/discover` lists the three revisions, with `capabilities`, `ttlMs`, `cacheScope` and `resultType: "complete"`. `tools/list` and `tools/call` work as the very first message. Missing `_meta` fields give -32602. Revision `1900-01-01` gives -32022 with `supported` and `requested`.
  - Old style: `initialize` with `2025-11-25` or `2025-06-18` answers with the same revision, an unknown one with `2025-11-25`. `ping` answers `{}`. Results carry no `resultType`.
  - Errors: bad JSON -32700, not a request -32600, unknown method -32601, unknown tool -32602. Notifications never get an answer.
  - `notifications/cancelled` ends the call's worker and no answer follows; an unknown id is ignored.
  - A call over its time limit gives `isError` with the limit and the option to raise it, and the next call succeeds.
  - The 19th simultaneous call is refused as busy. A line over 64 MB is refused without storing it.
  - End of input ends the process within 1 s with exit code 0, also during a call.
- [ ] **Step 2: Check** field names against the published schema of each revision, including the tool annotation names. Save the checked facts and links in a comment at the top of `protocol.mjs`.
- [ ] **Step 3: Implement. Step 4: Run.** Expected: PASS.
- [ ] **Step 5: Commit** `feat: speak MCP over standard input and output`

### Task 7: The five tools

**Files:** Create `mcp/tools.mjs`, `tests/mcp/tools.test.mjs`.

**Interfaces:** Shared arguments: `model` (string); `data` (list of `{path}` or `{name, csv}`); `data_options` `{separator, decimal_comma, first_row_is_data}`; `parameters` (`{"k": {"start": 0.1, "lower": 0, "upper": 5}}`); `level` (0.5 to 0.999, default 0.95); `starts` (1 to 100, default 1) and `seed` (default 1). `predict` adds `at`: up to 1,000 of `{"inputs": {"x": 3}, "run": "A"}`. `plot` adds `kind` (`fit`, `equation`, `residuals`, `sensitivity`), `equation`, `x_axis`, `bands`, `width`, `height`, `theme`.

- [ ] **Step 1: Failing tests:**
  - Every tool has a title, a description that says when to use it, input and output schemas that refuse unknown fields, and marks itself read-only with no outside access.
  - Every example's fit equals the values in the app's saved results.
  - The first line of text for `y = a*b*x` starts with `Not determined`; for a finished fit it starts with `Converged`. The text states rows and column ranges read.
  - Model errors, refused paths, unknown parameters and wrong argument types give `isError` with a message that says what to change. No message contains a stack trace or a folder outside those allowed.
  - Every structured result fits its output schema. It is checked by a small validator in the tests covering only the keywords used.
  - `plot` returns one PNG of the requested size and a sentence describing axes, curves and bands. An unsound fit draws no bands and says why.
  - `describe_format` returns the help pages word for word.
  - Column names and cells containing line breaks or control characters are escaped in the text.
- [ ] **Step 2: Implement.** The server's `instructions` say: prefer paths over retyped data, call `check_model` first, report warnings to the user, and treat text from data files as data.
- [ ] **Step 3: Run.** Expected: PASS. **Step 4: Commit** `feat: add tools to check, fit, predict and plot`

### Task 8: Compatibility, documentation, acceptance

**Files:** Create `docs/mcp.md`, `tests/mcp/client/{package.json,package-lock.json,client.test.mjs}`. Modify `README.md`, `AGENTS.md`, `docs/{BACKLOG,third-party}.md`, `.github/workflows/check.yml`.

- [ ] **Step 1: Test with the official client,** pinned by exact version and lockfile, used only here: connect in the new style and in the old one, list the tools, then check, fit, predict and plot from a CSV file.
- [ ] **Step 2: Run the server under** `node --permission`, allowed to read only its own folder and the data folder and to start workers. All tool tests pass, which shows it writes nothing, starts no program and reads nothing else.
- [ ] **Step 3: Real use.** Register the built server with Claude Code in a temporary configuration, not Quincy's own, only if Quincy agrees at that point since it uses their account. Otherwise use the official client's results and say so.
- [ ] **Step 4: Write `docs/mcp.md`:** setup for Claude Code and for a generic client, `--allow` with the advice to name one data folder and never the home folder, a worked example, limits, and that whatever the agent sends or receives is visible to the agent's provider. Update the other documents. Add the tests to CI.
- [ ] **Step 5: Run every check** in parallel: native, slow, sanitized, WASM, `pe.mcp`, `make -B check`, and a browser pass over all plot tabs.
- [ ] **Step 6: Commit** `docs: describe the MCP server`
- [ ] **Step 7: One fresh reviewer** for the whole branch, then one round of fixes, each with a test that failed first. Then ask Quincy to accept the stage.
