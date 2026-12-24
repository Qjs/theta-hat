#include "touch.h"

#include <math.h>
#include <string.h>

static const f32 SLOP = 9;          /* pixels a finger may stray in a tap */
static const f64 LONG = 0.4;        /* seconds until a still finger is a press */
static const f32 SLOWEST = 30;      /* pixels per second; a glide below this has ended */
static const f64 GLIDE = 0.3;       /* seconds in which a glide loses most of its speed */
static const f64 PAUSE = 0.08;      /* a finger still this long before it leaves gives no glide */

static PeTouchAct act(PeTouchKind kind, f32 x, f32 y) { return (PeTouchAct){.kind = kind, .x = x, .y = y, .factor = 1}; }
static PeTouchAct nothing(void) { return act(PE_TOUCH_NONE, 0, 0); }

static PeTouchAct scroll(const PeTouch *t, f32 by) {
    PeTouchAct a = act(PE_TOUCH_SCROLL, t->x0, t->y0);
    if (t->upright) a.dy = by;
    else a.dx = by;
    return a;
}

static int finger(const PeTouch *t, u64 id) {
    for (int i = 0; i < t->fingers && i < 2; i++)
        if (t->id[i] == id) return i;
    return -1;
}

static f32 apart(const PeTouch *t) { return hypotf(t->x[1] - t->x[0], t->y[1] - t->y[0]); }

PeTouchAct pe_touch_down(PeTouch *t, u64 id, f32 x, f32 y, f64 now, bool drags) {
    if (finger(t, id) >= 0) return nothing();
    if (t->fingers == 0) {
        const bool caught = t->speed != 0;
        memset(t, 0, sizeof *t);
        t->state = PE_TOUCH_HELD;
        t->fingers = 1;
        t->id[0] = id;
        t->x[0] = t->x0 = x;
        t->y[0] = t->y0 = y;
        t->since = t->last = now;
        t->drags = drags;
        t->caught = caught;
        return act(PE_TOUCH_POINT, x, y);
    }
    if (t->fingers >= 2) return nothing(); /* a third finger means nothing here */
    const bool pressed = t->state == PE_TOUCH_PRESSED;
    t->fingers = 2;
    t->id[1] = id;
    t->x[1] = x;
    t->y[1] = y;
    t->speed = 0;
    t->state = PE_TOUCH_PINCH;
    return pressed ? act(PE_TOUCH_RELEASE, t->x[0], t->y[0]) : nothing();
}

PeTouchAct pe_touch_move(PeTouch *t, u64 id, f32 x, f32 y, f64 now) {
    const int i = finger(t, id);
    if (i < 0) return nothing();
    const f32 dx = x - t->x[i], dy = y - t->y[i], before = t->state == PE_TOUCH_PINCH ? apart(t) : 0;
    const f64 took = now - t->last;
    t->x[i] = x;
    t->y[i] = y;
    switch (t->state) {
    case PE_TOUCH_HELD: {
        const f32 ax = fabsf(x - t->x0), ay = fabsf(y - t->y0);
        if (hypotf(ax, ay) < SLOP) return nothing();
        t->last = now;
        if (t->drags) {
            t->state = PE_TOUCH_PRESSED;
            return act(PE_TOUCH_PRESS, t->x0, t->y0);
        }
        t->state = PE_TOUCH_SCROLLING;
        t->upright = ay >= ax;
        return scroll(t, t->upright ? y - t->y0 : x - t->x0);
    }
    case PE_TOUCH_PRESSED: return act(PE_TOUCH_POINT, x, y);
    case PE_TOUCH_SCROLLING: {
        const f32 by = t->upright ? dy : dx;
        if (took > 0) { /* events can share a time; an even mix of old and new keeps the speed steady */
            t->speed = 0.5f * t->speed + 0.5f * by / (f32)took;
            t->last = now;
        }
        return scroll(t, by);
    }
    case PE_TOUCH_PINCH: {
        const f32 after = apart(t);
        PeTouchAct a = act(PE_TOUCH_ZOOM, (t->x[0] + t->x[1]) / 2, (t->y[0] + t->y[1]) / 2);
        if (before < 1 || after < 1) return nothing();
        a.factor = after / before;
        return a;
    }
    default: return nothing();
    }
}

PeTouchAct pe_touch_up(PeTouch *t, u64 id, f64 now) {
    const int i = finger(t, id);
    if (i < 0) return nothing();
    const PeTouchState was = t->state;
    if (t->fingers == 2) { /* the other finger of a pinch does nothing more */
        t->id[0] = t->id[1 - i];
        t->fingers = 1;
        t->state = PE_TOUCH_OVER;
        return nothing();
    }
    t->fingers = 0;
    t->state = PE_TOUCH_IDLE;
    if (was == PE_TOUCH_HELD && !t->caught) return act(PE_TOUCH_CLICK, t->x0, t->y0);
    if (was == PE_TOUCH_PRESSED) return act(PE_TOUCH_RELEASE, t->x[0], t->y[0]);
    if (was != PE_TOUCH_SCROLLING || now - t->last > PAUSE || fabsf(t->speed) < SLOWEST) t->speed = 0;
    t->last = now;
    return nothing();
}

PeTouchAct pe_touch_cancel(PeTouch *t) {
    const bool pressed = t->state == PE_TOUCH_PRESSED;
    const PeTouchAct a = act(PE_TOUCH_RELEASE, t->x[0], t->y[0]);
    memset(t, 0, sizeof *t);
    return pressed ? a : nothing();
}

PeTouchAct pe_touch_tick(PeTouch *t, f64 now) {
    if (t->state == PE_TOUCH_HELD && !t->caught && now - t->since >= LONG) {
        t->state = PE_TOUCH_PRESSED;
        return act(PE_TOUCH_PRESS, t->x0, t->y0);
    }
    if (t->state != PE_TOUCH_IDLE || t->speed == 0) return nothing();
    /* The distance under a speed that decays, so that it does not depend on how often it is asked. */
    const f32 left = (f32)exp(-(now - t->last) / GLIDE), by = t->speed * (f32)GLIDE * (1 - left);
    t->speed *= left;
    t->last = now;
    if (fabsf(t->speed) < SLOWEST) t->speed = 0;
    return scroll(t, by);
}

bool pe_touch_busy(const PeTouch *t) { return t->state == PE_TOUCH_HELD || (t->state == PE_TOUCH_IDLE && t->speed != 0); }
