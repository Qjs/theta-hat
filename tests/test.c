#include "fit.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    Data d;
    Fit f;
    assert(!parse(&d,"x,y\r\n 2, 5\r\n0,1\n1,3"));
    assert(!estimate(&d,LINE,&f));
    assert(fabs(f.a-2)<1e-12 && fabs(f.b-1)<1e-12 && f.sse<1e-24);
    assert(estimate(&d,DECAY,&f)==NULL && f.boundary);
    assert(parse(&d,"1,\n2,3"));
    assert(parse(&d,"nan,3"));
    assert(parse(&d,"2,3,4"));
    assert(!parse(&d,"1,1\n1,2") && estimate(&d,LINE,&f));
    assert(!parse(&d,"1,1\n2,2") && estimate(&d,DECAY,&f));
    assert(!parse(&d,"1,3\n2,3\n3,3") && estimate(&d,DECAY,&f));
    d.n=31;
    d.lo=-4;
    d.hi=11;
    for (int i=0;i<d.n;i++) d.p[i]=(Point){-4+i*.5,7*exp(-.35*i)-2};
    assert(!estimate(&d,DECAY,&f));
    assert(fabs(f.a-7)<1e-9 && fabs(f.b+2)<1e-9 && fabs(f.k-.7)<1e-9);
    assert(!f.boundary && f.sse<1e-18);
    puts("Native tests passed");
}
