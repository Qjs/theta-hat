# <img src="assets/logo/theta-hat.svg" width="36" alt=""> Theta-hat

**Fit your own equations to your own data, in the browser, and see how far you can trust the answer.**

### [Open the app](https://qjs.github.io/theta-hat/)

Type a model the way you would write it on paper, load a CSV file, and press Fit. You get each parameter with its standard error and confidence interval, the fitted curve with its bands, and a plain warning when your data cannot support an answer.

![Theta-hat after fitting bacterial survival at five temperatures: the model at the left, fitted lines with their bands, and a table of estimates](docs/images/fit.jpg)

- **Nothing to install and no account.** It runs in your browser tab.
- **Your data stay on your computer.** The app sends nothing anywhere and has no analytics.
- **Any algebraic model.** Nothing in it is specific to one field. It was made by an engineer for work such as reaction rates, microbial inactivation and time to failure.

In statistics, θ̂ ("theta hat") is the estimate of a parameter.

## Your first fit

1. [Open the app](https://qjs.github.io/theta-hat/) and pick **Examples → Heat inactivation at several temperatures**. This loads a model, data and start values.
2. Press **Fit**, or Ctrl+Enter.
3. Read the **Results** tab at the bottom right:

   ```text
   Parameter   Estimate ± SE    95% CI (lower, upper)
   D_ref       1.998 ± 0.031    (1.933, 2.062)
   z            7.02 ± 0.12     (6.78, 7.27)
   ```

   The data were made with D_ref = 2 and z = 7, so both intervals hold the true value.
4. Open the **Bootstrap** tab and press **Bootstrap**. The app draws 2,000 new data sets from yours, fits each one, and tells you whether the intervals hold up.

## Use your own data

**1. Prepare a CSV file.** The first row holds the column names, then one row per observation:

```csv
substrate,inhibitor,rate
0.5,0,1.527
1,0,2.765
0.5,1,1.163
```

Open it with **Open data**, drop it on the page, or paste cells from a spreadsheet. A preview shows how it will be read before anything changes. If a cell or line is wrong, the app says which.

**2. Write the model.** Use the names of your columns:

```text
rate = Vmax*substrate/(Km_app + substrate)
Km_app = Km*(1 + inhibitor/Ki)
```

You declare nothing. `rate`, `substrate` and `inhibitor` are columns, so they are data. `Km_app` has its own equation, so it is worked out along the way. Everything else (`Vmax`, `Km`, `Ki`) is a parameter to fit.

**3. Give start values.** In **Starts and bounds**, type a rough guess for each parameter, and limits if you know them. The right order of magnitude is usually enough.

**4. Press Fit**, then look at the **Residuals** tab. Points scattered evenly around zero are a good sign. A pattern means that the equation is missing something.

**5. Keep the work.** **File → Save project** writes one `.theta` file with the model, data and settings. **Save results** writes a text report. The app keeps nothing after you close the tab, so save first.

### More things a model can say

| Write | To |
|---|---|
| `fixed R = 8.314` | Use a known constant |
| `per_run start` | Fit a separate value for each group in a `run` column, and share the other parameters |
| `objective least_squares` | Fit by least squares. This is the default, so you may leave it out |
| `objective least_squares weights w` | Weight each row by a column `w` (1 divided by its variance) |
| `objective least_squares weights by_column` | Weight each measured column by its own scatter, when you measured several things |
| `objective normal`, `lognormal` or `gamma` | Fit by maximum likelihood with that distribution of the errors |

To fit a distribution to one column, with no equation behind it, make the model a single parameter:

```text
rate = middle
objective normal
```

The full guides are [Model language](help/model-language.md) and [Data format](help/data-format.md), also under **Help** in the app.

## What the tabs show

| Tab | Shows |
|---|---|
| Fit | Data, fitted curve, confidence and prediction bands, and the equation with its fitted values |
| Equations | The same for sub-equations such as `Km_app` |
| Residuals | What the model leaves unexplained |
| Sensitivity | How much each parameter moves the curve, and where |
| Compare | Several fits of the same data ranked by AICc, with a sentence on which one the data favour |
| Bootstrap | Histograms of the refitted parameters, with bias, standard errors and intervals beside those of the fit |
| Derivatives | The exact derivative of each equation by each parameter, as a formula |

![The Bootstrap tab: a histogram of refitted values for each parameter, and a table that compares the intervals of the fit with those of the bootstrap](docs/images/bootstrap.jpg)

## How to read the numbers

- **± is one standard error**, not the interval. The 95% interval is about twice as wide on each side, and more with few data.
- **The confidence interval (CI)** is for the true value of a parameter or of the curve. **The prediction interval (PI)** is for one new measurement, so it is wider.
- **"Not converged" or "cannot determine"** means that the values cannot be relied on. The app then shows no intervals.
- **"Determines only weakly"** means that there is a best value, but the data barely pin it down. The app names the parameters and, where it can, the input that does not vary enough.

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
- On a phone or a small window the app shows one pane at a time, with buttons at the bottom to change it. Phones were tested in an emulator only, not on real devices. Needs a browser with WebGL 2 and WebAssembly exceptions; tested in Chromium and Firefox on Linux.

Not supported yet: comparisons through MCP, custom likelihoods, counts (Poisson), differential equations. See [docs/BACKLOG.md](docs/BACKLOG.md).

## Use it from an AI agent

The same engine runs as a local [MCP](https://modelcontextprotocol.io) server. An agent such as Claude Code sends a model and data, and gets text, numbers or a graph back. The server opens no network connection and reads only the folders you allow, but your agent, and its provider, see what it sends and receives.

You need Node 22.13 or newer and the `build-web/mcp` folder from the web build below. Then:

```bash
claude mcp add theta-hat -- node /path/to/mcp/server.mjs --allow /path/to/data
```

[docs/mcp.md](docs/mcp.md) has the tools, an example and what to check in an agent's answer.

## Build

You need Git, CMake 3.25 or newer, a C17 and C++17 compiler, and Node 22 or newer for the web tests. The first build downloads two Boost header libraries with fixed checksums, and takes a few minutes to compile SymEngine.

```bash
git clone --recursive https://github.com/Qjs/theta-hat.git
cd theta-hat
```

**Web app.** Install and activate [Emscripten](https://emscripten.org) 5.0.0, then:

```bash
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web -j4
ctest --test-dir build-web --output-on-failure
tools/make_site.sh build-web site
python3 -m http.server 8123 --bind 127.0.0.1 --directory site
```

Open http://127.0.0.1:8123. The `site` folder is complete, licence texts included, and works on any static host without special headers. It is about 1 MB compressed.

**MCP server.** The web build also makes `build-web/mcp`, a folder you can move anywhere. For its test with the official MCP client, run `npm ci --ignore-scripts --prefix tests/mcp/official` and configure again.

**Desktop app and tests.** Install the SDL3 and OpenGL development files, then:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/theta-hat
```

Add `-DPE_APP=OFF` to build only the tests, which need no SDL3. `ctest -LE slow` leaves out the simulations that check the intervals.

## How it works

Your text is read by the app's own parser and never run as code. [SymEngine](https://github.com/symengine/symengine) works out the exact derivatives, and a Levenberg–Marquardt fit in C uses them. The tests compare fits with certified results from [NIST](https://www.itl.nist.gov/div898/strd/), run every example in the guides, and simulate thousands of data sets to see how often the intervals hold the true value.

| Folder | Holds |
|---|---|
| `src/core` | Parser, fitting and statistics in portable C99 |
| `src/sym` | Derivatives, through SymEngine |
| `src/session`, `src/engine`, `src/plot` | The app without a window, and its charts |
| `src/ui`, `web` | The interface, with SDL3, Dear ImGui and ImPlot, and the page around it |
| `mcp` | The server for AI agents |
| `examples`, `help` | Example models and data, all synthetic, and the guides |

## The original demo

The first line-and-decay demo is still here until its removal is agreed. It lives in `src/app.c`, `src/fit.*`, `web/index.html`, `web/main.mjs` and `web/bridge.mjs`, and shares no code with the new app. With Zig 0.13.0 or newer:

    make ZIG=zig -B check
    make ZIG=zig serve

It fits x,y pairs to y = a x + b or y = a exp(−k(x − x₀)) + b and gives no uncertainty estimates.

## Contribute

Reports of a wrong number, a confusing message or a model that will not fit are welcome in [Issues](https://github.com/Qjs/theta-hat/issues). A saved `.theta` project makes a problem easy to repeat, but it contains your data, so share only what may be public.

Before changing code, read [AGENTS.md](AGENTS.md), then [docs/BACKLOG.md](docs/BACKLOG.md) for what is planned.

## Licence

[MIT](LICENSE). The libraries and fonts it uses have their own licences, listed in [docs/third-party.md](docs/third-party.md).
