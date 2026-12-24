#pragma once
/* What fingers on a screen mean: a tap, a swipe that scrolls, a drag of something, or a pinch.
 * Needs no window. Positions are in pixels of the page and times in seconds. */
#include "q_util.h"

#include <stdbool.h>

typedef enum {
    PE_TOUCH_NONE,
    PE_TOUCH_POINT,   /* the finger is at x, y */
    PE_TOUCH_PRESS,   /* hold the mouse button down at x, y */
    PE_TOUCH_RELEASE, /* let it go */
    PE_TOUCH_CLICK,   /* both, at x, y */
    PE_TOUCH_SCROLL,  /* what began at x, y moves by dx, dy; only one of them is not 0 */
    PE_TOUCH_ZOOM     /* around x, y by a factor */
} PeTouchKind;

typedef struct {
    PeTouchKind kind;
    f32 x, y, dx, dy, factor;
} PeTouchAct;

typedef enum { PE_TOUCH_IDLE, PE_TOUCH_HELD, PE_TOUCH_PRESSED, PE_TOUCH_SCROLLING, PE_TOUCH_PINCH, PE_TOUCH_OVER } PeTouchState;

/* Zero it before first use. */
typedef struct {
    PeTouchState state;
    int fingers;
    u64 id[2];
    f32 x[2], y[2];
    f32 x0, y0;      /* where the first finger went down */
    f64 since, last; /* when it did, and the last movement */
    bool drags;      /* a swipe here belongs to the thing touched */
    bool upright;    /* the direction of the scroll */
    bool caught;     /* the touch stopped a glide, and is no tap */
    f32 speed;       /* of the scroll, in pixels per second; it glides on after the finger leaves */
} PeTouch;

/* drags: a swipe that begins here moves what is under it, as in a plot, and does not scroll. */
PeTouchAct pe_touch_down(PeTouch *t, u64 id, f32 x, f32 y, f64 now, bool drags);
PeTouchAct pe_touch_move(PeTouch *t, u64 id, f32 x, f32 y, f64 now);
PeTouchAct pe_touch_up(PeTouch *t, u64 id, f64 now);
/* The system took the touches away: nothing was meant by them. */
PeTouchAct pe_touch_cancel(PeTouch *t);
/* Call once a frame: a long touch becomes a press, and a scroll glides to its end. */
PeTouchAct pe_touch_tick(PeTouch *t, f64 now);
/* Does it need more frames without any new touch? */
bool pe_touch_busy(const PeTouch *t);
