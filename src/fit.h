#pragma once
#define MAX_ROWS 2048
typedef struct { double x, y; } Point;
typedef struct {
    Point p[MAX_ROWS];
    int n;
    double lo, hi;
} Data;

typedef enum { LINE, DECAY } Model;
// y = a * basis(x) + b. Decay amplitude is referenced to x0.
typedef struct {
    Model model;
    double a, b, k, x0, sse;
    int boundary;
} Fit;

// Returns NULL on success. Output is valid only on success.
const char *parse(Data *d, const char *csv);
const char *estimate(const Data *d, Model model, Fit *out);
double predict(Fit f, double x);
