/*
 * Unit test for src/app/motion.c (the UI's motion clock) and the colour
 * macro of the generated src/app/ui_tokens.h. Pure C, no Win32, no libm.
 *
 *   gcc -Isrc/app tests/motion_test.c src/app/motion.c -o motion_test
 *   cl /std:c17 /Isrc\app tests\motion_test.c src\app\motion.c
 */
#include <stdio.h>
#include "motion.h"
#include "ui_tokens.h"

static int fails, checks;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL line %d: ", __LINE__); \
                              printf(__VA_ARGS__); printf("\n"); } } while (0)

static double absd(double v) { return v < 0 ? -v : v; }

/* Independent reference: walk the curve's parameter t in tiny steps and take
 * the y whose x is closest (no Newton, no shared code with motion.c). */
static double ref_bezier(double x1, double y1, double x2, double y2, double x) {
    double best = 2.0, by = 0.0;
    const int n = 200000;
    for (int i = 0; i <= n; i++) {
        double t = (double)i / n, u = 1.0 - t;
        double bx = 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t;
        double d = absd(bx - x);
        if (d < best) {
            best = d;
            by = 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t;
        }
    }
    return by;
}

static void test_curves(void) {
    static const motion_curve_t cs[] = { MOTION_LINEAR, MOTION_OUT, MOTION_IN_OUT };
    static const double xs[] = { 0.05, 0.1, 0.25, 0.4, 0.5, 0.6, 0.75, 0.9, 0.97 };
    for (int c = 0; c < 3; c++) {
        double prev = -1.0;
        CHECK(motion_ease(cs[c], 0.0) == 0.0, "curve %d: f(0) = %.17g", c, motion_ease(cs[c], 0.0));
        CHECK(motion_ease(cs[c], 1.0) == 1.0, "curve %d: f(1) = %.17g", c, motion_ease(cs[c], 1.0));
        CHECK(motion_ease(cs[c], -3.0) == 0.0, "curve %d: f(-3) not clamped", c);
        CHECK(motion_ease(cs[c], 7.0) == 1.0, "curve %d: f(7) not clamped", c);
        /* monotonic, inside [0, 1] (neither curve overshoots: y1, y2 in [0, 1]) */
        for (int i = 0; i <= 1000; i++) {
            double v = motion_ease(cs[c], i / 1000.0);
            CHECK(v >= prev - 1e-12 && v >= 0.0 && v <= 1.0, "curve %d not monotonic at %d: %.9f after %.9f", c, i, v,
                  prev);
            prev = v;
        }
    }
    /* known mid values against the independent reference */
    for (size_t i = 0; i < sizeof(xs) / sizeof(xs[0]); i++) {
        double x = xs[i];
        double o = motion_ease(MOTION_OUT, x), ro = ref_bezier(0.22, 1, 0.36, 1, x);
        double io = motion_ease(MOTION_IN_OUT, x), rio = ref_bezier(0.65, 0, 0.35, 1, x);
        CHECK(absd(o - ro) < 1e-4, "out(%.2f) = %.6f, reference %.6f", x, o, ro);
        CHECK(absd(io - rio) < 1e-4, "in-out(%.2f) = %.6f, reference %.6f", x, io, rio);
        CHECK(motion_ease(MOTION_LINEAR, x) == x, "linear(%.2f)", x);
        /* in-out is point-symmetric about (0.5, 0.5) */
        CHECK(absd(io + motion_ease(MOTION_IN_OUT, 1.0 - x) - 1.0) < 1e-6, "in-out not symmetric at %.2f", x);
    }
    CHECK(absd(motion_ease(MOTION_IN_OUT, 0.5) - 0.5) < 1e-6, "in-out(0.5) = %.9f", motion_ease(MOTION_IN_OUT, 0.5));
    /* "out" is front-loaded: well past half way at a quarter of the time */
    CHECK(motion_ease(MOTION_OUT, 0.25) > 0.6, "out(0.25) = %.4f", motion_ease(MOTION_OUT, 0.25));
    /* a published value: CSS "ease" = cubic-bezier(0.25, 0.1, 0.25, 1) at 0.5 is 0.8024 */
    CHECK(absd(motion_bezier(0.25, 0.1, 0.25, 1.0, 0.5) - 0.8024033877) < 1e-4, "css ease(0.5) = %.6f",
          motion_bezier(0.25, 0.1, 0.25, 1.0, 0.5));
    /* the token values are what the spec says */
    CHECK(TOK_MOTION_CURVE_OUT_X1 == 0.22 && TOK_MOTION_CURVE_OUT_Y1 == 1 && TOK_MOTION_CURVE_OUT_X2 == 0.36 &&
          TOK_MOTION_CURVE_OUT_Y2 == 1, "out curve tokens");
    CHECK(TOK_MOTION_CURVE_IN_OUT_X1 == 0.65 && TOK_MOTION_CURVE_IN_OUT_Y1 == 0 &&
          TOK_MOTION_CURVE_IN_OUT_X2 == 0.35 && TOK_MOTION_CURVE_IN_OUT_Y2 == 1, "in-out curve tokens");
    CHECK(TOK_MOTION_DURATION_TICK == 16, "tick is %d ms (decision 16.9: 16)", TOK_MOTION_DURATION_TICK);
}

static void test_slots(void) {
    motion_t m, z = { 0, 0, MOTION_LINEAR, 0, 0, 0 };
    const motion_ms_t t0 = 5000000000LL;   /* > 2^32 ms (49.7 days of uptime): no 32-bit wrap */
    double prev;

    /* a fresh slot is at rest */
    CHECK(motion_done(&z, 0) && motion_value(&z, 123) == 0.0, "zero slot not at rest");

    motion_start(&m, t0, 200, MOTION_OUT, 10.0, 30.0, 0);
    CHECK(m.running, "not running after start");
    CHECK(motion_value(&m, t0) == 10.0, "first frame %.9f", motion_value(&m, t0));
    CHECK(!motion_done(&m, t0 + 199), "done before its time");
    CHECK(motion_value(&m, t0 + 199) < 30.0 && motion_value(&m, t0 + 199) > 29.0, "frame 199: %.6f",
          motion_value(&m, t0 + 199));
    /* snapping: at and after the end exactly "to" */
    CHECK(motion_done(&m, t0 + 200) && motion_value(&m, t0 + 200) == 30.0, "end frame %.17g",
          motion_value(&m, t0 + 200));
    CHECK(motion_value(&m, t0 + 100000) == 30.0, "long after the end");
    /* values move only one way */
    prev = 10.0;
    for (int i = 0; i <= 220; i += 4) {
        double v = motion_value(&m, t0 + i);
        CHECK(v >= prev && v <= 30.0, "not monotonic at %d ms: %.6f", i, v);
        prev = v;
    }
    /* mid value = from + (to - from) * ease(p) */
    CHECK(absd(motion_value(&m, t0 + 50) - (10.0 + 20.0 * motion_ease(MOTION_OUT, 0.25))) < 1e-12, "mid value");
    /* downward animation */
    motion_start(&m, t0, 150, MOTION_IN_OUT, 1.0, 0.0, 0);
    CHECK(absd(motion_value(&m, t0 + 75) - 0.5) < 1e-6, "in-out down mid %.6f", motion_value(&m, t0 + 75));
    CHECK(motion_value(&m, t0 + 150) == 0.0, "down end");

    /* time going backwards holds the first frame, never a value outside from..to */
    motion_start(&m, t0, 200, MOTION_LINEAR, 0.0, 1.0, 0);
    CHECK(motion_value(&m, t0 - 1000) == 0.0 && !motion_done(&m, t0 - 1000), "clock went backwards");
    CHECK(motion_progress(&m, t0 - 1) == 0.0, "progress before start");

    /* zero and negative durations: at the end at once */
    motion_start(&m, t0, 0, MOTION_OUT, 3.0, 7.0, 0);
    CHECK(!m.running && motion_done(&m, t0) && motion_value(&m, t0) == 7.0, "zero duration");
    motion_start(&m, t0, -50, MOTION_OUT, 3.0, 7.0, 0);
    CHECK(!m.running && motion_value(&m, t0 - 10) == 7.0, "negative duration");
    /* from == to: nothing to animate */
    motion_start(&m, t0, 200, MOTION_OUT, 4.0, 4.0, 0);
    CHECK(!m.running, "equal ends run");

    /* reduced motion / hidden window: instant */
    motion_start(&m, t0, 200, MOTION_OUT, 0.0, 1.0, 1);
    CHECK(!m.running && motion_done(&m, t0) && motion_value(&m, t0) == 1.0, "instant start");
    /* hidden while running: finish jumps to the end */
    motion_start(&m, t0, 200, MOTION_OUT, 0.0, 1.0, 0);
    motion_finish(&m);
    CHECK(!m.running && motion_value(&m, t0 + 1) == 1.0, "finish");

    /* settle marks a finished slot as at rest */
    motion_start(&m, t0, 100, MOTION_LINEAR, 0.0, 1.0, 0);
    CHECK(motion_settle(&m, t0 + 50) == 1 && m.running, "settle while running");
    CHECK(motion_settle(&m, t0 + 100) == 0 && !m.running && motion_value(&m, t0 + 100) == 1.0, "settle at end");

    /* set: at rest on a value */
    motion_start(&m, t0, 100, MOTION_LINEAR, 0.0, 1.0, 0);
    motion_set(&m, 0.5);
    CHECK(!m.running && motion_value(&m, t0) == 0.5, "set");
}

static void test_many(void) {
    motion_t a, b, c;
    motion_t *all[3] = { &a, &b, &c };
    motion_t *with_null[4] = { &a, NULL, &b, &c };
    const motion_ms_t t0 = 1000;
    motion_set(&a, 0);
    motion_set(&b, 0);
    motion_set(&c, 0);
    CHECK(!motion_any_running(all, 3, t0), "none running");
    motion_start(&b, t0, 150, MOTION_OUT, 0, 1, 0);
    motion_start(&c, t0, 300, MOTION_OUT, 0, 1, 0);
    CHECK(motion_any_running(all, 3, t0 + 10), "two running");
    CHECK(motion_any_running(all, 3, t0 + 200), "one still running");
    CHECK(!motion_any_running(all, 3, t0 + 300), "all done at 300");
    CHECK(motion_any_running(with_null, 4, t0 + 200) && !motion_any_running(with_null, 4, t0 + 301), "NULL slots");
    motion_start(&a, t0, 500, MOTION_LINEAR, 0, 1, 0);
    motion_finish_all(all, 3);
    CHECK(!motion_any_running(all, 3, t0 + 1) && motion_value(&a, t0 + 1) == 1.0 && motion_value(&c, t0 + 1) == 1.0,
          "finish_all");
}

static void test_colour(void) {
    /* lerp per channel: ends exact, no alpha, no channel bleeding */
    CHECK(motion_lerp_rgb(0x102030UL, 0xF0E0D0UL, 0.0) == 0x102030UL, "lerp 0");
    CHECK(motion_lerp_rgb(0x102030UL, 0xF0E0D0UL, 1.0) == 0xF0E0D0UL, "lerp 1");
    CHECK(motion_lerp_rgb(0x000000UL, 0xFFFFFFUL, 0.5) == 0x808080UL, "lerp half: %06lX",
          motion_lerp_rgb(0x000000UL, 0xFFFFFFUL, 0.5));
    CHECK(motion_lerp_rgb(0xFF0000UL, 0x00FF00UL, 0.5) == 0x808000UL, "lerp red/green: %06lX",
          motion_lerp_rgb(0xFF0000UL, 0x00FF00UL, 0.5));
    CHECK(motion_lerp_rgb(0x0000FFUL, 0x0000FFUL, 0.37) == 0x0000FFUL, "same colour");
    CHECK(motion_lerp_rgb(0x102030UL, 0xF0E0D0UL, -1.0) == 0x102030UL, "lerp clamp low");
    CHECK(motion_lerp_rgb(0x102030UL, 0xF0E0D0UL, 2.0) == 0xF0E0D0UL, "lerp clamp high");
    for (int i = 0; i <= 100; i++) {
        unsigned long v = motion_lerp_rgb(0x00FF00UL, 0x000000UL, i / 100.0);
        CHECK((v & 0xFF00FFUL) == 0, "bleed into other channels at %d: %06lX", i, v);
    }
    /* COLORREF from the generated header: 0xRRGGBB -> 0x00BBGGRR, the layout of
     * Win32's RGB(r, g, b) = r | g << 8 | b << 16 */
    CHECK(TOK_COLORREF(0x123456U) == 0x563412UL, "TOK_COLORREF(0x123456) = %06lX", TOK_COLORREF(0x123456U));
    CHECK(TOK_COLORREF(0xFF0000U) == 0x0000FFUL, "red");
    CHECK(TOK_COLORREF(0x00FF00U) == 0x00FF00UL, "green");
    CHECK(TOK_COLORREF(0x0000FFU) == 0xFF0000UL, "blue");
    {
        unsigned long r = 0x10, g = 0x11, b = 0x14;   /* color.dark.bg.base = #101114 */
        CHECK(TOK_COLORREF(TOK_COLOR_DARK_BG_BASE) == (r | g << 8 | b << 16), "bg.base as COLORREF %06lX",
              TOK_COLORREF(TOK_COLOR_DARK_BG_BASE));
        CHECK(TOK_COLOR_DARK_BG_BASE == 0x101114U && TOK_COLOR_LIGHT_BG_BASE == 0xF6F7F9U, "token values");
    }
}

static void test_cycle(void) {
    const motion_ms_t s = 7000000000LL;
    CHECK(motion_cycle(s, s, 1200) == 0.0, "cycle start");
    CHECK(absd(motion_cycle(s, s + 300, 1200) - 0.25) < 1e-12, "cycle quarter");
    CHECK(absd(motion_cycle(s, s + 1200 + 600, 1200) - 0.5) < 1e-12, "cycle wraps");
    CHECK(motion_cycle(s, s - 5, 1200) == 0.0, "cycle before start");
    CHECK(motion_cycle(s, s + 5, 0) == 0.0, "cycle period 0");
    /* 30 fps cap: a new frame every 33.3 ms, so a 16 ms tick repaints every other time */
    CHECK(motion_frame(s, s, 30) == 0 && motion_frame(s, s + 33, 30) == 0 && motion_frame(s, s + 34, 30) == 1,
          "frames %d %d %d", (int)motion_frame(s, s, 30), (int)motion_frame(s, s + 33, 30),
          (int)motion_frame(s, s + 34, 30));
    CHECK(motion_frame(s, s + 1000, 30) == 30, "30 frames per second");
    CHECK(motion_frame(s, s - 1, 30) == -1, "frame before start");
    {
        int changes = 0;
        long long last = motion_frame(s, s, TOK_MOTION_FPS_SPIN_CAP);
        for (int t = 0; t <= 1000; t += TOK_MOTION_DURATION_TICK) {
            long long f = motion_frame(s, s + t, TOK_MOTION_FPS_SPIN_CAP);
            if (f != last) { changes++; last = f; }
        }
        CHECK(changes >= 28 && changes <= TOK_MOTION_FPS_SPIN_CAP, "%d repaints in one second at a 16 ms tick", changes);
    }
}

int main(void) {
    test_curves();
    test_slots();
    test_many();
    test_colour();
    test_cycle();
    printf("motion_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
