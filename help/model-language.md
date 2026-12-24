# Model language

A model is a few lines of text. Each line is an equation or a setting. Anything after # is a comment.

```model valid
# A straight line
y = a*x + b
```

## What names mean

You do not declare anything. The app works out each name:

- A name that matches a data column is an input, such as x.
- An equation whose name matches a data column is compared with that column, such as y.
- An equation with any other name is a sub-equation, worked out along the way.
- Every other name is a parameter to fit, such as a and b.

A new parameter needs a start value before you can fit. If a name you meant as a column shows up as a parameter, check its spelling and capital letters.

Names start with a letter and use letters, digits and underscores. Function names, setting words and pi are reserved.

## Equations

Write a name, an equals sign and an expression. You may use several equations, in any order.

```model valid
y = A*exp(-k*x) + B
k = k0*(1 + c*z)
```

Multiplication always needs a star, and a name can have only one equation.

```model invalid
y = 2x + b
```

```model invalid
y = a*x
y = b*x
```

Equations cannot depend on themselves.

```model invalid
y = a*g
g = y + 1
```

## Operators

- a + b, a - b, a*b and a/b
- a^b for powers. 2^3^2 means 2^(3^2), and -2^2 means -(2^2).
- Parentheses group as usual.
- Inside if: a < b, a <= b, a > b and a >= b

```model valid
y = -(a + b)*x^2/c - d
```

## Functions

- exp(x): e to the power x
- log(x): natural logarithm
- log10(x): logarithm to base 10
- sqrt(x): square root
- sin(x), cos(x), tan(x): angles in radians
- tanh(x): hyperbolic tangent
- abs(x): size without the sign
- min(a, b), max(a, b): the smaller or larger of two values
- if(test, a, b): a when the test holds, otherwise b

```model valid
y = if(x < x0, a, a + b*(x - x0))
```

abs, min, max and if can have a sharp corner. A parameter that sets where the corner lies may be hard to fit.

```model invalid
y = a*sinh(x)
```

## Fixed values

Use fixed for a known constant. It is not fitted.

```model valid
y = a*exp(-b/(r*x))
fixed r = 8.314
```

The number pi is built in, so you need not fix it.

```model valid
y = 2*pi*sqrt(x/k)
```

A fixed value must be a number, or worked out from numbers.

```model invalid
y = a*x + c
fixed c = x
```

## Parameters per run

Use per_run when a parameter differs between groups of rows. Your data then needs a run column. All other parameters are shared by every run.

```model valid
y = start - rate*x
per_run start
```

## Objective

The fit makes the sum of squared differences between measured and predicted values as small as possible. You may say so, but need not:

```model valid
y = a*x + b
objective least_squares
```

If some measurements are more certain than others, add a column of weights and name it here. A weight is 1 divided by the variance of that measurement. Only the ratios between weights matter.

```model valid
y = a*x + b
objective least_squares weights w
```

### Several measured columns

Least squares counts every measurement alike, whatever column it is in. When one column scatters far more than another, in its own units, it decides the fit almost alone, and the app warns you. You can then weight each column by its own scatter. This is off unless you ask for it:

```model valid
p = A*exp(-k*t)
q = c*(1 - exp(-k*t))
objective least_squares weights by_column
```

The fit finds the size of the errors of each column together with the parameters, so your choice of units no longer matters. The Status pane lists a residual standard deviation for each column. Compare both ways of weighting in the Compare tab.

- Each measured column needs at least 3 values, and should have many more: its scatter is judged from them.
- A column whose equation is wrong looks noisy, and then counts for less. Look at the Residuals tab for each column.
- It cannot be combined with a column of weights.

### Choosing a distribution

Least squares treats the errors as normal and equally large. Many measurements are not like that: sizes, times and concentrations cannot be negative, and large ones often scatter more. Name a distribution instead, and the fit finds the parameters that make your measurements most probable. This is called maximum likelihood.

```model valid
y = a*exp(-k*x)
objective gamma
```

- objective normal: errors are normal and equally large. The estimates are those of least squares, and the size of the errors is reported as SD.
- objective lognormal: the logarithm of a measurement is normal. The equation gives the median. SD is that of the natural logarithm, so 0.1 means errors of about 10%.
- objective gamma: the equation gives the mean, and the standard deviation is a fixed share of it: 1 divided by the square root of the shape. A shape of 25 means errors of about 20%.

With lognormal and gamma every measurement and every prediction must be greater than 0. Their intervals for the measured curve and for new measurements stay above 0 too, and are longer on the upper side.

These three work with one measured column so far, and only least_squares takes weights. For normal errors in several columns, use least_squares weights by_column.

```model invalid
y = a*x + b
objective gamma weights w
```

To describe a plain sample, with no input column, make the equation a single parameter. Use the name of your column for y, and remove any other equation and objective. No start value is needed, as the fit begins at the mean:

```model valid
y = middle
objective lognormal
```

## Reading the results

After a fit, the Results tab of the Parameters pane lists each parameter as estimate ± standard error, then the lower and upper limit of its confidence interval, such as 4.012 ± 0.071 (3.860, 4.164). Start values and limits for the fit are in the tab beside it.

Save results writes a text file, and Copy results puts the same text on the clipboard. It has the model, how the fit went, the parameters and the predictions.

- ± is followed by one standard error. It is not the interval: the 95% interval is about twice as wide on each side, and more with few data.
- CI is the confidence interval, for the true value of a parameter or of the curve.
- PI is the prediction interval, for one new measurement. Parameters have none. With weights it is left out, because the weight of a new measurement is not known.
- Estimates are rounded to match their standard error, which has two significant digits.

If you use several estimates together somewhere else, their standard errors alone are not enough: estimates from one fit are usually correlated.

## Equations as formulas

The Fit and Equations tabs show the plotted equation as a formula above the plot. After a fit it holds the fitted values, rounded as in Results, and the fixed values. A parameter with one value per run keeps its name. If the fit cannot be relied on, the names stay. For further calculations use the values in the saved results rather than reading them off the formula.

The Derivatives tab shows each equation with its derivative by every parameter. A derivative that is always zero is left out.

- k_ref is shown as k with ref as a subscript, and k0 as k with subscript 0.
- Greek letters can be spelled out: mu_max is shown as the letter mu with subscript max.
- A name that begins with a function name, such as log_n, stays as typed, so that it does not look like a logarithm.
- ln is the natural logarithm, which you type as log.

## Comparing fits

Every fit you can rely on is added to the Compare tab. Change the equation or the objective, fit again, and the two stand side by side. Fitting the same model again replaces its entry. Any change to the data empties the table, because only fits of the same measurements can be compared.

- Log-likelihood says how probable the fit makes your measurements. Higher is better, but more parameters always raise it.
- K counts the parameters, with one more for the size of the errors.
- AICc is 2K minus twice the log-likelihood, plus a correction for few measurements. Lower is better. Only differences matter: its own value means nothing.
- Difference is how far a fit is above the lowest. Below 2, the data cannot tell the two apart. Above 10, they clearly favour the lower one.
- Weight is the share of the support a fit has among those listed.

The histogram shows your measurements. For a plain sample, each curve is the fitted distribution. For an equation with inputs, each stepped line is the number of measurements that fit expects in every bar.

AICc ranks the fits you tried. The best of them can still be a poor description, so look at the histogram and the Residuals tab too. A fit is left out, with the reason, if its curve passes through every measurement or if there are too few measurements for its parameters.

Do not compare a fit of a column with a fit of its logarithm: these are different measurements. Use objective lognormal instead.

## What intervals mean

A 95% confidence interval comes from a procedure that covers the true value in about 95% of repeated experiments. A prediction interval is wider: it is for one new measurement.

These intervals assume that the model is right, that errors are independent, and that they follow the objective: normal and equally large after weighting, unless you chose another distribution. For strongly curved models or few data they are approximate.

## When the data are not enough

One set of data can hold several measured columns, and a model can have several equations that share parameters. All of them are fitted at once. But a fit can only find what the data show, so the Status pane and the saved results tell you when they show too little:

- Cannot determine, or cannot tell apart: other values fit just as well. The app shows no intervals.
- Determines only weakly: there is a best value, but its interval is wide beside it, and either a change in one parameter can be made up by others or an input hardly varies. The intervals are shown. Do not rely on the value alone.
- An input is the same in every row, hardly varies, or changes in step with another: this is usually the cause. No calculation can replace the missing variation. Add data where that input changes, or fix a parameter you know from elsewhere, such as fixed k = 0.5.
- One measured column hardly counts: another column scatters more than 10 times as much, in its own units, and least squares counts all of them alike. Use objective least_squares weights by_column, described above.

A warning can also mean that the model has more parameters than the question needs. Compare it with a simpler one in the Compare tab.

## Checking the intervals with a bootstrap

The intervals above treat the model as nearly straight around the estimate. A bootstrap does not. The Bootstrap tab draws many new data sets from yours, fits each one, and looks at how far the estimates spread. Fit first, then choose what to draw:

- Residuals: the fitted curve plus errors drawn from your own residuals. For independent errors that are equally large after weighting.
- Fitted distribution: takes the place of Residuals when the objective names a distribution. New measurements are drawn from that distribution as fitted, so it must be a good description of your data.
- Rows: whole rows of the data. For independent rows whose errors differ in size. If parameters have one value per run, rows are drawn within each run.
- Whole runs: for rows that are related within a run. It needs about 10 runs or more, and says nothing about a parameter with one value per run.

Each histogram shows the refitted values of one parameter. The curve over it is the spread that the standard error of the fit assumes. If the bars follow the curve, the intervals of the fit were good enough. If the bars lean to one side or are wider, use the bootstrap limits.

The Results tab then puts both answers side by side:

- Corrected ± SE is the estimate with its bias taken off, then the bootstrap standard error. Bias is how far the refits lie from the estimate on average. A curved model can give estimates that are too high or too low on average.
- CI holds the bootstrap limits. They need not lie equally far from the estimate.
- Width change compares the width of the bootstrap interval with that of the fit. Wider is not worse: it means the interval of the fit was too narrow.

A bootstrap checks an estimate; it cannot add information to your data. It does not correct a wrong model, and with very few measurements it is itself only rough. When the bias is small beside the standard error, keep the estimate of the fit.

Some refits may fail. They are counted and left out, with a warning above 5%. The same seed gives the same result again.

After a bootstrap, the Fit and Equations tabs take their bands from the refits. Clear the Bootstrap box there to see those of the fit.

- The confidence band holds the middle of the refitted curves at each point.
- The prediction band adds one new error to each refit. With least squares the errors are drawn from your residuals, slightly blurred, so the band can be uneven when your errors are. With the other objectives they come from the fitted distribution.
- Both are widened for few data, as the intervals are.
- There is no band where the equation has no value in some of the refits, or for an equation with a parameter of one run when whole runs were drawn. The app says so.
- For the lognormal and gamma objectives, a lower limit stops at 0.

The predictions listed in saved results keep the limits of the fit.
