# <img src="assets/logo/theta-hat.svg" width="36" alt=""> Theta-hat · QED Laboratory

In statistics, θ̂ ("theta hat") is an estimated parameter.

Fit your own equations to your own data, in the browser. Type a model, load a CSV file, and get estimates with confidence and prediction intervals, residuals and sensitivities. Everything runs on your computer: there is no hosted server, no account and no telemetry.

    rate = Vmax*substrate/(Km_app + substrate)
    Km_app = Km*(1 + inhibitor/Ki)

AI agents can use the same engine through a [local MCP server](docs/mcp.md): they send a model and data, and get text, numbers or a graph back.

Names that match a data column are inputs or measurements. Every other name is a parameter to fit. Nothing in the program is specific to one field; the four bundled examples are only examples.

## Build

You need CMake 3.25 or newer, a C17 and C++17 compiler, Node 22 or newer for the web tests, and an internet connection for the first build, which downloads two Boost header libraries with fixed checksums.

    git submodule update --init --recursive

**Web app.** Install [Emscripten](https://emscripten.org) 5.0.0 and activate it, then:

    emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
    cmake --build build-web -j4
    ctest --test-dir build-web --output-on-failure
    python3 -m http.server 8123 --bind 127.0.0.1 --directory build-web

Open http://127.0.0.1:8123/theta-hat.html. To publish the app, copy `theta-hat.html`, `.js` and `.wasm`, and `theta-hat-worker.js` and `.wasm`, to one folder on any static host, together with the licence texts named in [docs/third-party.md](docs/third-party.md). They are about 1 MB compressed. The host needs no special headers.

**MCP server.** The web build also makes `build-web/mcp`, a complete folder that needs only Node 22.13 or newer. [docs/mcp.md](docs/mcp.md) shows how to connect it to an agent. For its test with the official MCP client, run `npm ci --ignore-scripts --prefix tests/mcp/official` and configure again.

**Desktop app and tests.** Install SDL3 and OpenGL development files, then:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j4
    ctest --test-dir build --output-on-failure
    ./build/theta-hat

Add `-DPE_APP=OFF` to build only the tests, which need no SDL3. `ctest -L slow` runs the interval coverage simulations and `ctest -LE slow` leaves them out. SymEngine takes a few minutes to compile the first time.

## Use

1. Type a model, or pick one from the Examples menu.
2. Open, drop or paste a CSV file. A preview shows how it will be read before anything changes.
3. Give each parameter a start value, and bounds if you have them.
4. Press Fit.

Help in the app, also in [help/data-format.md](help/data-format.md) and [help/model-language.md](help/model-language.md), defines the file format and model language with examples of what works and what is refused. The tests run every one of those examples.

## What it does

- Exact derivatives of your equations, worked out by SymEngine and shown as formulas in the Derivatives tab.
- The fitted equation as a formula above its plot, with the fitted values in it.
- Least squares by Levenberg–Marquardt with bounds, several equations at once, and parameters shared between runs or separate for each. Weights are optional: from a column of the data, or each measured column by its own scatter.
- Maximum likelihood with a normal, lognormal or gamma distribution of the errors.
- Several fits of the same data side by side: AICc, a sentence on which one the data favour, and a histogram with the fitted distributions.
- Standard errors and 80 to 99% intervals for parameters. Pointwise confidence bands for curves and sub-equations, and prediction bands for measurements.
- A bootstrap by residuals, the fitted distribution, rows or whole runs: histograms of the refitted parameters, bias, standard errors and intervals beside those of the fit, and a sentence on whether they agree. It also gives confidence and prediction bands.
- Project files (`.theta`): the model, data and settings as text, to continue or share. After opening, a new fit is compared with the saved estimates.
- A plain statement when the data cannot determine a parameter, or only weakly, naming the parameters and, where one stands out, the input that does not vary enough. No intervals when it cannot be determined.

## Limits

- Files up to 8 MB, 10,000 rows, 256 columns, 32 files at a time.
- 64 fitted parameters, 32 inputs, 64 equations.
- Bands, prediction intervals and the intervals shown after a fit are linearized. They assume the model is right and that errors are independent and follow the objective: normal and of equal variance after weighting, or the distribution you chose. For strongly curved models or few data they are approximate; the bootstrap checks them.
- Bootstrap bands were checked in simulations with 10 points per data set. 95% bands for the curve held it in 94 to 97% of cases, and bands for a new measurement in 93 to 97%. The predictions in saved results keep the limits of the fit.
- A fit finds a minimum near its start values, which need not be the best one. Try other starts if the curve looks wrong.
- The normal, lognormal and gamma objectives take one measured column and no weights. For normal errors in several columns there is `least_squares weights by_column`. The gamma has a constant shape. In simulations with a gamma of shape 1.5, a very strong scatter, 95% intervals for a scale parameter held the truth in 93% of cases.
- With weights by column and 15 rows, 95% intervals held the truth in 94 to 95% of simulated cases. With fewer rows they are likely to be somewhat too short.
- AICc compares only the fits you made, for the same measurements.
- No parameter bounds are applied to the intervals, and none are shown for an estimate that sits on a bound.
- Built for a desktop-size window. Needs a browser with WebGL 2 and WebAssembly exceptions; tested in Chromium and Firefox on Linux.

Not supported yet: comparisons through MCP, custom likelihoods, counts (Poisson), differential equations. See [docs/BACKLOG.md](docs/BACKLOG.md).

## The original demo

The first line-and-decay demo is still here until its removal is agreed. It lives in `src/app.c`, `src/fit.*`, `web/index.html`, `web/main.mjs` and `web/bridge.mjs`, and shares no code with the new app. With Zig 0.13.0 or newer:

    make ZIG=zig -B check
    make ZIG=zig serve

It fits x,y pairs to y = a x + b or y = a exp(−k(x − x₀)) + b and gives no uncertainty estimates.

## Development

Start with [AGENTS.md](AGENTS.md) and [docs/BACKLOG.md](docs/BACKLOG.md). The design is in [docs/superpowers/specs](docs/superpowers/specs).
