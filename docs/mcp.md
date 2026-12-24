# Use it from an AI agent

The MCP server lets an agent such as Claude Code fit your equations to your data with the same engine as the app. The agent sends a model and a CSV file and gets back text, numbers or a graph.

It runs on your computer, only while the agent uses it. It opens no network connection, writes no files and starts no other programs.

**Your agent sees what it sends and what comes back.** If the agent runs at a provider, so does your provider. A file given by its path is read here, but its column names, run names, ranges and results are part of the answer.

## Set it up

You need Node 22.13 or newer and the folder `build-web/mcp` from the [web build](../README.md#build). You can move the folder anywhere; nothing else is needed.

For Claude Code, with your own two paths:

    claude mcp add theta-hat -- node /path/to/mcp/server.mjs --allow /path/to/data

Start Claude Code in your data folder, or give it the full path of the file. It looks for files where it was started, and is refused if that is not an allowed folder.

For other clients that start a local server, the usual form is:

```json
{
  "mcpServers": {
    "theta-hat": {
      "command": "node",
      "args": ["/path/to/mcp/server.mjs", "--allow", "/path/to/data"]
    }
  }
}
```

| Option | Meaning |
|---|---|
| `--allow FOLDER` | Let the server read files in this folder and the folders inside it. Repeat it for more folders. Without it the server reads no files and takes data only as text. |
| `--timeout SECONDS` | Stop a call after this long, 1 to 600. The default is 60. |

Allow one folder that holds only the data for the work at hand, never your home folder. Links that lead out of the folder are refused.

## Tools

| Tool | Gives |
|---|---|
| `describe_format` | The rules for [models](../help/model-language.md) and [data files](../help/data-format.md) |
| `check_model` | What each name and column was taken for, missing start values, and errors with their place |
| `fit_model` | Estimates, standard errors, intervals, correlations and warnings |
| `predict` | Values at new points, with confidence and prediction intervals |
| `plot` | A PNG graph: the fit, one equation, the residuals or the sensitivities |

Every call stands alone. `predict` and `plot` fit again each time, so they need the model, the data and the start values too.

## Bootstrap

`fit_model`, `predict` and `plot` take `bootstrap`, which refits many data sets drawn from yours to check the intervals. `{}` takes the defaults.

| Field | Meaning |
|---|---|
| `draw` | `residuals`, `fitted` (the distribution of the objective), `rows` or `runs`. The default, `auto`, takes the residuals, or the fitted distribution when the objective names one. [What each assumes](../help/model-language.md#checking-the-intervals-with-a-bootstrap) |
| `refits` | 100 to 20000. The default is 2000. |
| `seed` | The same seed gives the same result. The default is 1. |

The answer then has a `bootstrap` part with the bias, standard error and limits of each parameter, and a sentence on whether they agree with the fit. The values in `estimates` stay those of the fit. The limits in `predict` and the bands in `plot` come from the bootstrap, and `intervals_from` says so. If your data allow no such bootstrap, a warning says why and the limits are those of the fit.

## Example

With `examples/exponential-decay` allowed, ask your agent:

> Fit y = A*exp(-k*x) + B to data.csv, starting from A = 1, k = 1, B = 0. Show me the graph.

It calls `plot` with

```json
{
  "model": "y = A*exp(-k*x) + B",
  "data": [{"path": "data.csv"}],
  "parameters": {"A": {"start": 1}, "k": {"start": 1, "lower": 0}, "B": {"start": 0}}
}
```

and gets the picture together with

```text
Converged after 18 steps.
Parameters: estimate ± standard error (95% CI)
  A = 4.012 ± 0.071  (3.860, 4.164)
  k = 0.470 ± 0.022  (0.423, 0.518)
  B = 0.940 ± 0.051  (0.830, 1.049)

Log-likelihood 19.839, AICc -28.344, counting 4 parameters with the size of the scatter
Sum of squares 0.0964603, 14 degrees of freedom, residual standard deviation 0.0830062.
Graph: y against x, 1 curve. 95% pointwise bands. Darker: the curve itself. Lighter: one new measurement.
Data read: 17 rows
  x: input, 17 numbers, 0 to 8
  y: output, 17 numbers, 0.937 to 4.953
```

The text rounds each estimate to match its standard error. `fit_model` also lists the first 20 measurements with their predictions. The structured part of the answer has every value in full, with the model, options and engine version used. Some agents, Claude Code among them, read only the structured part. It carries the same verdict, messages and values.

## Check what your agent tells you

- **A converged fit can still be weak.** If the summary goes on with "Warning:", the data determine a parameter only weakly, or one measured column drowns out another. The agent should pass that on with the numbers.
- **The result begins by saying whether it can be relied on.** This is the first line of the text, and `status` and `summary` in the structured part. After "Not converged" or "Not determined" the answer has values but no standard errors or intervals. An agent should pass that on. If it reports such values as findings, it is wrong.
- **Prefer files to pasted tables.** An agent that retypes a long table can change digits. Compare "Data read" with your file: rows, and the smallest and largest number of each column.
- **Treat files from others with care.** Column and run names from a file reach the agent as text, and someone could write instructions there. The server shows them on one line with control and invisible characters written out, but it cannot tell what they mean.

## Limits

- 8 MB for each file, 32 files, 64 MB for each message, and the [limits of the app](../README.md#limits).
- Two calls run at once and 16 wait. More are refused with a message.
- Each call has 512 MB of memory for its calculation and stops after the `--timeout`.
- With a column of weights, no limits are given for a new measurement, because its weight is not known.
- The [statistical limits](../README.md#limits) of the app apply here too.

## If something fails

| Message | What to do |
|---|---|
| This server reads no files | Add `--allow` with the folder of your data |
| There is no file … in the folders this server may read | Check the path. Relative paths start from the first allowed folder. The answer is the same for a missing file and one outside. |
| This took longer than 60 s and was stopped | Use fewer `starts`, `refits` or rows, or a larger `--timeout` |

Protocol revisions 2026-07-28, 2025-11-25 and 2025-06-18 are supported, over standard input and output only.
