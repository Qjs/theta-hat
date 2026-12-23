#include "fit.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *spaces(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r') ++p;
    return p;
}

const char *parse(Data *d, const char *p) {
    d->n = 0;
    d->lo = INFINITY;
    d->hi = -INFINITY;
    if (!strncmp(p,"x,y",3) && (!*spaces(p+3) || *spaces(p+3)=='\n')) p+=3;
    while (*(p=spaces(p))) {
        if (*p=='\n') { ++p; continue; }
        if (d->n == MAX_ROWS) return "Too many rows (2048 maximum).";
        char *end;
        double x = strtod(p,&end);
        if (end==p || *spaces(end)!=',') return "Expected two columns separated by a comma.";
        p=spaces(end)+1;
        p=spaces(p);
        if (*p=='\n') return "Missing y value.";
        double y = strtod(p,&end);
        if (end==p || (*spaces(end) && *spaces(end)!='\n'))
            return "Expected one numeric y value per row.";
        if (!isfinite(x) || !isfinite(y) || fabs(x)>1e50 || fabs(y)>1e50)
            return "Use finite numbers with magnitude at most 1e50.";
        d->p[d->n++]=(Point){x,y};
        d->lo=fmin(d->lo,x);
        d->hi=fmax(d->hi,x);
        p=spaces(end);
    }
    return d->n ? NULL : "Paste some observations first.";
}

static double basis(Fit f, double x) {
    return f.model==LINE ? x : exp(-f.k*(x-f.x0));
}

double predict(Fit f, double x) { return f.a*basis(f,x)+f.b; }

// Profile out amplitude and offset with centered two-column least squares.
static Fit trial(const Data *d, Model m, double rate) {
    Fit f={.model=m,.x0=d->lo,.k=rate,.sse=INFINITY};
    double u[MAX_ROWS], mu=0, my=0, uu=0, uy=0;
    for (int i=0;i<d->n;i++) {
        u[i]=basis(f,d->p[i].x);
        mu+=(u[i]-mu)/(i+1);
        my+=(d->p[i].y-my)/(i+1);
    }
    for (int i=0;i<d->n;i++) {
        double h=u[i]-mu;
        uu+=h*h;
        uy+=h*(d->p[i].y-my);
    }
    if (uu<=0) return f;
    f.a=uy/uu;
    f.b=my-f.a*mu;
    f.sse=0;
    for (int i=0;i<d->n;i++) {
        double r=d->p[i].y-(f.a*u[i]+f.b);
        f.sse+=r*r;
    }
    if (!isfinite(f.sse)) f.sse=INFINITY;
    return f;
}

const char *estimate(const Data *d, Model m, Fit *out) {
    double span=d->hi-d->lo;
    if (d->n<2 || span<1e-50) return "Provide distinct x values with a wider range.";
    if (m==LINE) {
        *out=trial(d,m,0);
        return isfinite(out->sse) ? NULL : "Numerical failure.";
    }
    if (m!=DECAY) return "Unknown model.";
    int interior=0, varied=0;
    for (int i=0;i<d->n;i++) {
        interior |= d->p[i].x>d->lo && d->p[i].x<d->hi;
        varied |= d->p[i].y!=d->p[0].y;
    }
    if (!interior || !varied) return "Decay needs three distinct x values and varying y.";
    // Search log(k * span), then refine the best grid neighborhood.
    const double step=log(1e6)/96, start=log(1e-3);
    Fit best={.sse=INFINITY};
    int j=0;
    for (int i=0;i<=96;i++) {
        Fit t=trial(d,m,exp(start+i*step)/span);
        if (t.sse<best.sse) { best=t; j=i; }
    }
    double l=start+(j?j-1:0)*step, h=start+(j<96?j+1:96)*step;
    for (int i=0;i<60;i++) {
        double a=l+(h-l)/3, b=h-(h-l)/3;
        Fit left=trial(d,m,exp(a)/span), right=trial(d,m,exp(b)/span);
        if (left.sse<best.sse) best=left;
        if (right.sse<best.sse) best=right;
        if (left.sse<right.sse) h=b; else l=a;
    }
    if (!isfinite(best.sse)) return "Numerical failure.";
    best.boundary=best.k*span<=0.001001 || best.k*span>=999;
    *out=best;
    return NULL;
}
