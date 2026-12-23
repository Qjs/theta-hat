# Examples

All data here is synthetic: made by `tools/make_examples.py` from the true values below with random
scatter from a fixed seed: normal noise, unless the table says otherwise. None of it was measured.

| Example | Shows | True values | Noise (standard deviation) |
|---|---|---|---|
| `exponential-decay` | One input | A = 4, k = 0.5, B = 1 | 0.08 |
| `michaelis-menten` | Two inputs and a sub-equation | Vmax = 10, Km = 2.5, Ki = 1.2 | 0.15 |
| `arrhenius` | Weights and fixed values | k_ref = 0.05, Ea = 52000 | 3% of the value; w = 1/variance |
| `heat-inactivation` | Runs with their own start | D_ref = 2, z = 7; log_N0 = 7.0, 7.4, 7.8, 8.1, 8.4 by run | 0.12 |
| `time-to-failure` | Distributions, maximum likelihood and AICc | mean_life = 2400 | Gamma distribution of shape 2.5 |

`params.csv` holds start values, bounds and, for the tests, the true values.
