#include "ui/fingers.h"
#include "touch.h"
#include "ui/editor.h"
#include "ui/theme.h"

#include <float.h>
#include <math.h>

typedef struct {
    ImVec2_c lo, hi;
    const ImGuiWindow *in;
    bool drags;
} Area;

static SDL_Window *window;
static PeTouch touch;
static Area plot; /* at most one plot can be dragged or pinched at a time */
static int plot_frame = -10;
static bool used;
static bool on_key;            /* the touch began on the row of keys over the phone's keyboard */
static ImGuiWindow *scrolled;  /* by the present swipe */
static ImVec2_c owed;          /* scrolling not yet done */
static f32 zoom;               /* pinching not yet done, as a logarithm */

/* One step of the wheel changes a plot by this much. Small steps make a pinch look smooth. */
static const f32 PINCH_RATE = 0.03f;
static f32 wheel_rate;

void pe_fingers_init(SDL_Window *w) {
    window = w;
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0"); /* these would click at once, before a swipe can be told from a tap */
}

static f64 seconds(void) { return (f64)SDL_GetTicksNS() / 1e9; }

static ImGuiWindow *window_at(ImVec2_c p) {
    ImGuiWindow *w = NULL, *under = NULL;
    igFindHoveredWindowEx(p, false, &w, &under);
    return w;
}

static bool on_plot(ImVec2_c p) {
    if (igGetFrameCount() - plot_frame > 1 || p.x < plot.lo.x || p.x > plot.hi.x || p.y < plot.lo.y || p.y > plot.hi.y) return false;
    return window_at(p) == plot.in; /* not on a menu above it */
}

static void point(f32 x, f32 y) {
    ImGuiIO_AddMouseSourceEvent(igGetIO_Nil(), ImGuiMouseSource_TouchScreen);
    ImGuiIO_AddMousePosEvent(igGetIO_Nil(), x, y);
}
static void button(bool down) { ImGuiIO_AddMouseButtonEvent(igGetIO_Nil(), ImGuiMouseButton_Left, down); }
/* A finger that has left points at nothing, so that no button stays lit and no hint stays open. */
static void leave(void) { point(-FLT_MAX, -FLT_MAX); }

/* The innermost window around a point that can scroll this way. */
static ImGuiWindow *scrollable(ImVec2_c p, bool upright) {
    for (ImGuiWindow *w = window_at(p); w; w = w->ParentWindow) {
        if ((upright ? w->ScrollMax.y : w->ScrollMax.x) > 0) return w;
        if (!(w->Flags & ImGuiWindowFlags_ChildWindow)) break;
    }
    return NULL;
}

static void perform(PeTouchAct a) {
    switch (a.kind) {
    case PE_TOUCH_NONE: break;
    case PE_TOUCH_POINT: point(a.x, a.y); break;
    case PE_TOUCH_PRESS:
        point(a.x, a.y);
        button(true);
        break;
    case PE_TOUCH_RELEASE:
        button(false);
        leave();
        break;
    case PE_TOUCH_CLICK:
        point(a.x, a.y);
        button(true);
        button(false);
        if (!on_plot((ImVec2_c){a.x, a.y})) leave(); /* a tap on a plot keeps the values there in view */
        break;
    case PE_TOUCH_SCROLL:
        if (!scrolled) {
            scrolled = scrollable((ImVec2_c){a.x, a.y}, a.dy != 0);
            leave();
        }
        owed.x += a.dx;
        owed.y += a.dy;
        break;
    case PE_TOUCH_ZOOM:
        if (!on_plot((ImVec2_c){a.x, a.y})) break;
        point(a.x, a.y);
        zoom += logf(a.factor);
        break;
    }
}

bool pe_fingers_event(const SDL_Event *e) {
    if (e->type == SDL_EVENT_MOUSE_MOTION || e->type == SDL_EVENT_MOUSE_BUTTON_DOWN) used = false;
    if (e->type != SDL_EVENT_FINGER_DOWN && e->type != SDL_EVENT_FINGER_MOTION && e->type != SDL_EVENT_FINGER_UP &&
        e->type != SDL_EVENT_FINGER_CANCELED)
        return false;
    int w = 1, h = 1;
    SDL_GetWindowSize(window, &w, &h);
    const ImVec2_c p = {e->tfinger.x * (f32)w, e->tfinger.y * (f32)h};
    const u64 id = e->tfinger.fingerID;
    used = true;
    if (e->type == SDL_EVENT_FINGER_DOWN) {
        if (!touch.fingers) {
            on_key = pe_editor_key(p.x, p.y, false);
            scrolled = NULL;
            owed = (ImVec2_c){0, 0};
            zoom = 0;
        }
        if (!on_key) perform(pe_touch_down(&touch, id, p.x, p.y, seconds(), on_plot(p) && plot.drags));
    } else if (on_key) {
        if (e->type == SDL_EVENT_FINGER_UP) pe_editor_key(p.x, p.y, true);
        if (e->type != SDL_EVENT_FINGER_MOTION) on_key = false;
    } else if (e->type == SDL_EVENT_FINGER_MOTION) {
        perform(pe_touch_move(&touch, id, p.x, p.y, seconds()));
    } else if (e->type == SDL_EVENT_FINGER_UP) {
        const bool pinched = touch.state == PE_TOUCH_OVER;
        perform(pe_touch_up(&touch, id, seconds()));
        if (pinched) leave();
    } else {
        perform(pe_touch_cancel(&touch));
    }
    return true;
}

void pe_fingers_frame(void) {
    if (used && igGetIO_Nil()->WantTextInput) igSetNavCursorVisible(false); /* the caret shows the place already */
    perform(pe_touch_tick(&touch, seconds()));
    if (scrolled && owed.x != 0) igSetScrollX_WindowPtr(scrolled, scrolled->Scroll.x - owed.x);
    if (scrolled && owed.y != 0) igSetScrollY_WindowPtr(scrolled, scrolled->Scroll.y - owed.y);
    owed = (ImVec2_c){0, 0};

    ImPlotInputMap *map = ImPlot_GetInputMap();
    if (wheel_rate == 0) wheel_rate = map->ZoomRate;
    const f32 step = logf(1 + 2 * PINCH_RATE);
    const bool pinching = fabsf(zoom) >= step;
    map->ZoomRate = pinching || touch.state == PE_TOUCH_PINCH ? PINCH_RATE : wheel_rate;
    if (!pinching) return;
    ImGuiIO_AddMouseWheelEvent(igGetIO_Nil(), 0, zoom > 0 ? 1.0f : -1.0f);
    zoom -= zoom > 0 ? step : -step;
}

bool pe_fingers_busy(void) { return pe_touch_busy(&touch); }
bool pe_fingers_used(void) { return used; }

void pe_fingers_plot(f32 height) {
    plot.lo = igGetCursorScreenPos();
    plot.hi = (ImVec2_c){plot.lo.x + igGetContentRegionAvail().x, plot.lo.y + height};
    plot.in = igGetCurrentWindow();
    plot.drags = igGetScrollMaxY() <= 0;
    plot_frame = igGetFrameCount();
}
