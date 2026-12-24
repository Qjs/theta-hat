/* Taps, swipes, drags and pinches. */
#include "suites.h"
#include "touch.h"
#include "unity.h"

#include <math.h>

static void a_tap_clicks_where_it_began(void) {
    PeTouch t = {0};
    TEST_ASSERT_EQUAL(PE_TOUCH_POINT, pe_touch_down(&t, 7, 100, 200, 0, false).kind);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_move(&t, 7, 104, 203, 0.05).kind); /* fingers are not steady */
    const PeTouchAct a = pe_touch_up(&t, 7, 0.1);
    TEST_ASSERT_EQUAL(PE_TOUCH_CLICK, a.kind);
    TEST_ASSERT_EQUAL_FLOAT(100, a.x);
    TEST_ASSERT_EQUAL_FLOAT(200, a.y);
    TEST_ASSERT_FALSE(pe_touch_busy(&t));
}

static void a_swipe_scrolls_one_way_and_never_clicks(void) {
    PeTouch t = {0};
    pe_touch_down(&t, 1, 100, 200, 0, false);
    PeTouchAct a = pe_touch_move(&t, 1, 103, 180, 0.02);
    TEST_ASSERT_EQUAL(PE_TOUCH_SCROLL, a.kind);
    TEST_ASSERT_EQUAL_FLOAT(0, a.dx);
    TEST_ASSERT_EQUAL_FLOAT(-20, a.dy);
    a = pe_touch_move(&t, 1, 130, 170, 0.04); /* it keeps its direction */
    TEST_ASSERT_EQUAL_FLOAT(0, a.dx);
    TEST_ASSERT_EQUAL_FLOAT(-10, a.dy);
    TEST_ASSERT_EQUAL_FLOAT(200, a.y); /* what scrolls is what was touched first */
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_up(&t, 1, 0.05).kind);
}

static f32 glide(f64 frame, f64 pause) {
    PeTouch t = {0};
    pe_touch_down(&t, 1, 0, 500, 0, false);
    for (int i = 1; i <= 10; i++) pe_touch_move(&t, 1, 0, 500 - 10.0f * (f32)i, 0.01 * i);
    pe_touch_up(&t, 1, 0.1 + pause);
    f32 sum = 0;
    f64 now = 0.1 + pause;
    for (int i = 0; i < 2000 && pe_touch_busy(&t); i++) sum += pe_touch_tick(&t, now += frame).dy;
    TEST_ASSERT_FALSE(pe_touch_busy(&t));
    return sum;
}

static void a_flick_glides_to_an_end(void) {
    const f32 fast = glide(1.0 / 120, 0), slow = glide(1.0 / 30, 0);
    TEST_ASSERT_TRUE(fast < -100 && fast > -400);
    TEST_ASSERT_FLOAT_WITHIN(10, fast, slow); /* the same at any frame rate */
    TEST_ASSERT_EQUAL_FLOAT(0, glide(1.0 / 60, 0.5)); /* the finger rested first */
}

static void a_touch_that_stops_a_glide_is_no_tap(void) {
    PeTouch t = {0};
    pe_touch_down(&t, 1, 0, 500, 0, false);
    for (int i = 1; i <= 5; i++) pe_touch_move(&t, 1, 0, 500 - 20.0f * (f32)i, 0.01 * i);
    pe_touch_up(&t, 1, 0.05);
    TEST_ASSERT_TRUE(pe_touch_busy(&t));
    pe_touch_down(&t, 2, 0, 300, 0.1, false);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_up(&t, 2, 0.15).kind);
    TEST_ASSERT_FALSE(pe_touch_busy(&t));
}

static void a_drag_presses_where_it_began(void) {
    PeTouch t = {0};
    pe_touch_down(&t, 1, 50, 60, 0, true);
    PeTouchAct a = pe_touch_move(&t, 1, 80, 60, 0.02);
    TEST_ASSERT_EQUAL(PE_TOUCH_PRESS, a.kind);
    TEST_ASSERT_EQUAL_FLOAT(50, a.x);
    a = pe_touch_move(&t, 1, 90, 65, 0.04);
    TEST_ASSERT_EQUAL(PE_TOUCH_POINT, a.kind);
    TEST_ASSERT_EQUAL_FLOAT(90, a.x);
    TEST_ASSERT_EQUAL(PE_TOUCH_RELEASE, pe_touch_up(&t, 1, 0.06).kind);
}

static void a_long_touch_presses_once(void) {
    PeTouch t = {0};
    pe_touch_down(&t, 1, 50, 60, 0, false);
    TEST_ASSERT_TRUE(pe_touch_busy(&t));
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_tick(&t, 0.2).kind);
    TEST_ASSERT_EQUAL(PE_TOUCH_PRESS, pe_touch_tick(&t, 0.5).kind);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_tick(&t, 0.6).kind);
    TEST_ASSERT_EQUAL(PE_TOUCH_POINT, pe_touch_move(&t, 1, 90, 60, 0.7).kind); /* selects text */
    TEST_ASSERT_EQUAL(PE_TOUCH_RELEASE, pe_touch_up(&t, 1, 0.8).kind);
}

static void two_fingers_zoom_and_end_quietly(void) {
    PeTouch t = {0};
    pe_touch_down(&t, 1, 100, 100, 0, true);
    pe_touch_move(&t, 1, 120, 100, 0.01);
    TEST_ASSERT_EQUAL(PE_TOUCH_RELEASE, pe_touch_down(&t, 2, 220, 100, 0.02, true).kind); /* the drag is over */
    const PeTouchAct a = pe_touch_move(&t, 2, 320, 100, 0.03);
    TEST_ASSERT_EQUAL(PE_TOUCH_ZOOM, a.kind);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 2, a.factor);
    TEST_ASSERT_EQUAL_FLOAT(220, a.x);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_down(&t, 3, 0, 0, 0.04, true).kind);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_up(&t, 1, 0.05).kind);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_move(&t, 2, 10, 10, 0.06).kind);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_up(&t, 2, 0.07).kind);
    pe_touch_down(&t, 4, 5, 5, 1, false);
    TEST_ASSERT_EQUAL(PE_TOUCH_CLICK, pe_touch_up(&t, 4, 1.1).kind); /* and the next tap works */
}

static void fingers_on_one_spot_do_not_divide_by_zero(void) {
    PeTouch t = {0};
    pe_touch_down(&t, 1, 100, 100, 0, true);
    pe_touch_down(&t, 2, 100, 100, 0, true);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_move(&t, 2, 300, 100, 0.01).kind);
    TEST_ASSERT_TRUE(isfinite(pe_touch_move(&t, 2, 310, 100, 0.01).factor));
}

static void a_cancelled_touch_leaves_nothing_pressed(void) {
    PeTouch t = {0};
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_cancel(&t).kind);
    pe_touch_down(&t, 1, 50, 60, 0, true);
    pe_touch_move(&t, 1, 90, 60, 0.1);
    TEST_ASSERT_EQUAL(PE_TOUCH_RELEASE, pe_touch_cancel(&t).kind);
    TEST_ASSERT_EQUAL(PE_TOUCH_NONE, pe_touch_up(&t, 1, 0.2).kind);
}

void suite_touch(void) {
    RUN_TEST(a_tap_clicks_where_it_began);
    RUN_TEST(a_swipe_scrolls_one_way_and_never_clicks);
    RUN_TEST(a_flick_glides_to_an_end);
    RUN_TEST(a_touch_that_stops_a_glide_is_no_tap);
    RUN_TEST(a_drag_presses_where_it_began);
    RUN_TEST(a_long_touch_presses_once);
    RUN_TEST(two_fingers_zoom_and_end_quietly);
    RUN_TEST(fingers_on_one_spot_do_not_divide_by_zero);
    RUN_TEST(a_cancelled_touch_leaves_nothing_pressed);
}
