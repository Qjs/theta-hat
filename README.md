# Parameter Estimation · QED Laboratory

Fit two-column data locally in a browser. C99 implements the numerical core, CSV reader, result markup and SVG plot. The browser supplies controls, file access and a small ES module loader. No server computation, bundler, npm dependencies or telemetry.

## Quick start

The starter archive includes a compiled web/fit.wasm for immediate preview. From its root run:

    python3 -m http.server 8080 --bind 127.0.0.1 --directory web

Open http://127.0.0.1:8080. The example loads automatically. Choose a model and paste values or select a file. Edit values and press Fit model to refit.

## Build and verify

On Linux install make, a native C compiler, Python 3 with venv and Node 22+. Zig provides the C cross-compiler and WASI libc. All application computation is C.

    python3 -m venv .venv
    . .venv/bin/activate
    python3 -m pip install ziglang==0.13.0
    make -B check
    make serve

With an existing Zig 0.13.0 install use make ZIG=zig check and make ZIG=zig serve. The first build may take a minute. The generated WASM is gitignored. Run make after cloning and deploy the resulting web/ directory to any static host over HTTPS or localhost.

## Data and models

Use unquoted numeric x,y pairs with an optional literal x,y header on the first line. Blank lines and CRLF work. Limits are 128 KiB, 2048 rows, magnitude up to 1e50 and x span at least 1e-50. Use ordinary engineering units and rescale extreme data. All rows have equal weight.

- Line uses y = a x + b.
- Decay uses y = a exp(−k(x − x₀)) + b, where x₀ is the minimum observed x. Amplitude may be negative. k has units of inverse x.
- SSE is the sum of squared vertical residuals. RMSE is sqrt(SSE/n).

The decay solver evaluates 97 logarithmically spaced rates over 0.001 ≤ k · span(x) ≤ 1000. Each trial fits a and b analytically. A ternary search refines the best neighborhood. This is a bounded heuristic. Flat profiles, nearly coincident x values or a poor model can give misleading coefficients even with small residuals. A boundary warning is only one diagnostic. No uncertainty estimates yet.

## Development

Start with AGENTS.md and docs/BACKLOG.md. The first task adds a structured result API before extending the model language. Keep any existing repository instructions when integrating this starter.
