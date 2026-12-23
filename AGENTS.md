# Working on Parameter Estimation

Build a local, interactive fitting tool for engineers. Preserve the working example at every merge. Follow the user's requested scope. For an open-ended development pass choose the first unblocked issue in docs/BACKLOG.md. Read its acceptance criteria and inspect existing changes before editing.

## Boundaries

- src/fit.h and src/fit.c are portable C99. Keep numerical code independent of browsers, plotting and filesystem access. Use double precision and caller-owned buffers. Document ownership, failure semantics and units.
- src/app.c owns the WASM boundary and presentation of results. Its single shared workspace is synchronous. The input pointer accepts up to 131072 UTF-8 bytes. run(length, model) returns a borrowed NUL-terminated string valid until the next call. Model IDs are 0 for line and 1 for decay. Preserve the demo ABI when extending it.
- web/bridge.mjs handles memory and instantiation. web/main.mjs handles DOM events. Keep parsing, numerical work and chart construction in C. No remote input processing or analytics. Never insert user text into generated HTML or execute user equations as code.
- Keep native and WASM paths equivalent. Avoid fast-math, silent numeric fallbacks, unbounded recursion and heap growth proportional to solver iterations. Document new dependencies and keep generated files out of commits.

## Workflow

1. State the issue ID, expected behavior and test plan. Reproduce bugs or add a small failing fixture first.
2. Implement one coherent change. Preserve unrelated files and user edits.
3. Run make check. After build changes run make -B check. For UI work serve web/ and exercise the sample, file import, a failed fit and recovery. Note any checks you could not run.
4. Test numeric outputs with explicit absolute and relative tolerances. Include a degenerate case. Prefer independent analytical references over a duplicate solver.
5. Update the relevant docs and issue status when criteria pass. Summarize changes, checks, numerical limitations and the next unblocked issue. Leave commit, push and deployment to the user's instructions.
