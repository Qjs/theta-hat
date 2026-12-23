#include "fit.h"
#include <stdio.h>
#include <math.h>
#include <string.h>

static char input[131073], html[524288];
static Data d;
static size_t used;
char *input_ptr(void) { return input; }

// All strings are internal constants. Never interpolate input into markup.
#define emit(...) do { \
    int nbytes=snprintf(html+used,sizeof html-used,__VA_ARGS__); \
    if (nbytes<0 || (size_t)nbytes>=sizeof html-used) return "Output overflow."; \
    used+=(size_t)nbytes; \
} while (0)

static double px(double x) { return 86+590*(x-d.lo)/(d.hi-d.lo); }
static double py(double y,double lo,double hi) { return 234-210*(y-lo)/(hi-lo); }

const char *run(unsigned bytes, int model) {
    if (bytes>=sizeof input || memchr(input,0,bytes)) return "Invalid input size or embedded NUL.";
    input[bytes]=0;
    used=0;
    Fit f;
    const char *error=parse(&d,input);
    if (!error) error=estimate(&d,(Model)model,&f);
    if (error) return error;
    emit("<h2>%s</h2><div class='metrics'>",model?"a exp(−k(x − x₀)) + b":"a x + b");
    emit("<div>a<strong>%.7g</strong></div><div>b<strong>%.7g</strong></div>",f.a,f.b);
    if (model) emit("<div>k<strong>%.7g</strong></div><div>x₀<strong>%.7g</strong></div>",f.k,f.x0);
    emit("<div>RMSE<strong>%.5g</strong></div></div>",sqrt(f.sse/d.n));
    if (f.boundary) emit("<p>Rate reached a search limit. Treat coefficients with caution.</p>");
    double lo=INFINITY,hi=-INFINITY;
    for (int i=0;i<d.n;i++) {
        double v=predict(f,d.p[i].x);
        lo=fmin(lo,fmin(v,d.p[i].y));
        hi=fmax(hi,fmax(v,d.p[i].y));
    }
    if (hi==lo) { double pad=fmax(1,fabs(lo)*0.1); hi+=pad; lo-=pad; }
    emit("<svg viewBox='0 0 710 280' role='img' aria-label='Observed points and fitted curve'>");
    for (int i=0;i<=4;i++) {
        double y=24+i*52.5;
        emit("<path d='M86 %g H676' stroke='#dbe3e7'/><text x='76' y='%g' text-anchor='end'>%.3g</text>",y,y+4,hi-i*(hi-lo)/4);
        emit("<text x='%g' y='260' text-anchor='middle'>%.3g</text>",86+i*147.5,d.lo+i*(d.hi-d.lo)/4);
    }
    emit("<polyline fill='none' stroke='#007f76' stroke-width='3' points='");
    for (int i=0;i<=512;i++) {
        double x=d.lo+(d.hi-d.lo)*i/512;
        emit("%.2f,%.2f ",px(x),py(predict(f,x),lo,hi));
    }
    emit("'/>");
    for (int i=0;i<d.n;i++)
        emit("<circle cx='%.2f' cy='%.2f' r='4' fill='#df642f' stroke='white'/>",px(d.p[i].x),py(d.p[i].y,lo,hi));
    emit("</svg><footer>%d observations · SSE %.6g</footer>",d.n,f.sse);
    return html;
}
