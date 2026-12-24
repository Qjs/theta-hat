# Working on Theta-hat

Theta-hat is a local, interactive fitting tool for engineers. Preserve the working example at every merge. Follow the user's requested scope. For an open-ended development pass choose the first approved, unblocked stage in docs/BACKLOG.md. Read its acceptance criteria and inspect existing changes before editing.

## Boundaries

- **Generic first.** No code outside `examples/`, `help/` and tests may name or special-case a particular model, field or parameter. The test `pe.generic` checks this. A feature that one example needs must be useful for any model.
- `src/core` is portable C99: parser, tape, CSV, tables, binding, linear algebra, fitting, statistics and plot data. Keep it independent of windows, browsers, plotting libraries and file access. Use double precision and caller-owned buffers. Document ownership, failure semantics and units.
- `src/sym` is the only C++ of our own. It has a C interface, catches every C++ exception, and turns a syntax tree into a tape. Nothing else may include SymEngine headers.
- C code uses the short names of `src/q_util.h`: `f64`, `f32`, `u8`, `u32`, `u64`, `ARRAY_LEN`, `MIN`, `MAX`, `CLAMP`. Counts and indices stay `int`, sizes in bytes `size_t`. Headers start with `#pragma once`. `MIN`, `MAX` and `CLAMP` evaluate an argument twice and do not handle NaN as `fmin` and `fmax` do, so keep those where a value may be NaN.
- `src/session` and `src/import` hold the application state without a window. Put behavior there, with a test, rather than in `src/ui`. Results are cleared on any change to the model, data or parameters.
- `src/engine` and `src/plot` run without a window: a session as C calls with JSON results, and charts drawn into memory. The app and the MCP server draw with the same `src/plot`.
- `mcp/` is the MCP server around the engine module, for Node, with no npm packages at run time. It opens no socket, writes no file, starts no program, reads only inside `--allow` folders, and writes nothing but messages to standard output. Each call runs in its own thread. `docs/mcp.md` is its user guide.
- `src/ui` and `src/main.c` are C17 and only draw and forward input. `src/platform` opens, saves and pastes. `web/shell.html` is the page around the web app. `src/touch` tells taps, swipes, long presses and pinches apart without a window. Check UI work at phone size too: 375x812, 812x375 and with the phone's keyboard open.
- User text is parsed by our own parser and never executed as code or inserted into HTML. A tape is data and is bounds-checked before use. No remote processing of input, no analytics and no network requests beyond the app's own files.
- Keep native and WASM paths equivalent. Avoid fast-math, silent numeric fallbacks, unbounded recursion and heap growth proportional to solver iterations.
- Never show a plausible number without its warning: an unconverged, unidentifiable or bounded fit says so and shows no intervals.
- `help/*.md` is the definition users read. Change it together with the behavior; the tests run its examples. Messages say what is wrong, where, and what to do.
- Document new dependencies in `docs/third-party.md`, pin them, and keep generated files out of commits.

### The original demo

`src/fit.*`, `src/app.c`, `web/index.html`, `web/main.mjs` and `web/bridge.mjs` stay unchanged and `make check` keeps passing until the owner agrees to remove them. `src/app.c` owns that WASM boundary: one synchronous shared workspace, input up to 131072 UTF-8 bytes, `run(length, model)` with 0 for line and 1 for decay, returning a borrowed string valid until the next call. The new app shares no code with it.

## Workflow

1. State the stage or issue, expected behavior and test plan. Reproduce bugs or add a small failing fixture first.
2. Implement one coherent change. Preserve unrelated files and user edits.
3. Run the native and web tests with `ctest`, as described in README.md, and `make check` while the demo exists. For UI work open the web build in a real browser and exercise an example, file import, a failed fit and recovery. Note any checks you could not run.
4. Test numeric outputs with explicit absolute and relative tolerances. Include a degenerate case. Prefer independent analytical references over a duplicate solver.
5. Update the relevant docs and issue status when criteria pass. Summarize changes, checks, numerical limitations and the next unblocked issue. Leave commit, push and deployment to the user's instructions.
