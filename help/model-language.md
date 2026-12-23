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

## What intervals mean

A 95% confidence interval comes from a procedure that covers the true value in about 95% of repeated experiments. A prediction interval is wider: it is for one new measurement.

These intervals assume that the model is right, that errors are independent and normal, and that they are equally large after weighting. For strongly curved models or few data they are approximate.

If the data cannot determine a parameter, the app says so and shows no intervals.
