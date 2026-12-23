# Implementation queue

Baseline implemented in the starter: CSV, line, profiled exponential fit, observed points and fitted curve, native and WASM tests.

## PE-001 · Structured fit results · ready

Expose a versioned C API for fit results independent of HTML. Preserve the existing browser demo. Add a status enum, sample count, model, parameter values, reference x, SSE, RMSE and boundary flag. Specify validity on failure. Provide WASM scalar accessors or a documented serialized format so consumers need no compiler struct offsets.

- Use x,y pairs (0,1), (1,3), (2,5) for a=2, b=1 and zero SSE.
- Use (0,5), (1,3), (2,2), (3,1.5) for a=4, b=1 and k=ln(2). Test coefficients within 1e-8 absolute in native and WASM tests.
- A successful fit followed by invalid CSV must expose failure without stale results. Reject unknown models. Verify the existing plot still renders.
- Exclude parser redesign, new solvers and styling changes.

## PE-002 · Residual diagnostics · after PE-001

Return observed minus predicted in original row order. Render a second SVG sharing the x range with a zero reference. Handle zero residuals. Verify sum of residual squares against SSE on noisy and unsorted data. Clear both plots on errors.

## PE-003 · Expression evaluator · independent

Implement a bounded C parser for decimal literals, x, named parameters, parentheses, unary minus, + - * / ^ and exp, log, sin, cos. Compile once into an arena and evaluate repeatedly. Specify right-associative powers, -2^2 = -4 and first-use parameter order. Reject invalid domains, unknown functions and excessive nesting with source offsets. Test native and WASM. No optimizer changes.

## PE-004 · Forward derivatives · after PE-003

Evaluate value and derivative for one seeded parameter per pass. Expose Jacobian rows. Compare against analytical derivatives and central differences over valid domains. Document handling of nonpositive bases for powers. Check memory limits and invalid derivatives.

## PE-005 · Nonlinear least squares · after PE-001 and PE-004

Implement scaled Levenberg–Marquardt with augmented QR, bounded iterations, explicit termination reasons and accepted-step history. Compare synthetic decay fits against the profiled solver. Exercise poor starts, rank deficiency and domain failures. Keep the existing solver selectable.

## PE-006 · Interactive model editor · after PE-005

Edit expressions, stable parameter names and initial values. Show parser offsets and convergence status. Preserve initials by name on edits. Test invalid expressions and recovery. Plot only validated finite values.

## PE-007 · Inference · after PE-006

Implement local covariance and pointwise mean confidence and observation prediction intervals under independent homoscedastic Gaussian errors. Document assumptions, n − rank degrees of freedom and linearization. Suppress unsupported inference for rank deficiency, boundary solutions and insufficient degrees of freedom. Benchmark against an independent linear regression fixture.
