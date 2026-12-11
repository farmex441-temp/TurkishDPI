/*
 * TurkishDPI - the UI's motion clock: easing curves and animation slots.
 *
 * Pure C, no Win32 (tests/motion_test.c runs it without a window). The caller
 * supplies the time: milliseconds of a monotonic clock as a 64-bit value
 * (ui.c: QueryPerformanceCounter). Nothing here wraps after 49 days.
 *
 * Rules (docs/design/V3-SPEC.md section 8):
 *   - curves: linear, "out" = cubic-bezier(0.22, 1, 0.36, 1),
 *     "in-out" = cubic-bezier(0.65, 0, 0.35, 1);
 *   - the last frame snaps exactly to the end value;
 *   - reduced motion and a hidden window: an animation is at its end at once
 *     (motion_start with instant, motion_finish / motion_finish_all);
 *   - a "fade" is a colour lerp toward the solid background (no alpha):
 *     motion_lerp_rgb.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_MOTION_H
#define TURKISHDPI_MOTION_H

typedef long long motion_ms_t;   /* monotonic milliseconds, 64-bit */

typedef enum { MOTION_LINEAR = 0, MOTION_OUT, MOTION_IN_OUT } motion_curve_t;

typedef struct {
    motion_ms_t start;    /* when it started */
    int duration;         /* ms; <= 0: at its end at once */
    motion_curve_t curve;
    double from, to;
    int running;          /* 0: at rest on "to" (also never started: to = from = 0) */
} motion_t;

/* Eased progress for linear progress t; t is clamped to [0, 1], f(0) = 0 and
 * f(1) = 1 exactly. */
double motion_ease(motion_curve_t c, double t);

/* Evaluates the cubic bezier through (0,0), (x1,y1), (x2,y2), (1,1) at x
 * (x clamped to [0, 1]); x1, x2 must lie in [0, 1]. */
double motion_bezier(double x1, double y1, double x2, double y2, double x);

/* Starts an animation from -> to at time now. instant (reduced motion, window
 * hidden, control not visible): it is at its end at once. */
void motion_start(motion_t *m, motion_ms_t now, int duration, motion_curve_t curve, double from, double to,
                  int instant);

/* Sets the slot to rest on v (no animation). */
void motion_set(motion_t *m, double v);

/* Linear progress in [0, 1] at now (1 when done; 0 while now is before the
 * start, i.e. a clock that went backwards holds the first frame). */
double motion_progress(const motion_t *m, motion_ms_t now);

/* The value at now: from + (to - from) * ease(progress); exactly "to" once
 * done. */
double motion_value(const motion_t *m, motion_ms_t now);

/* 1 once the animation has reached its end (or was never running). Does not
 * change the slot: motion_settle() does. */
int motion_done(const motion_t *m, motion_ms_t now);

/* Marks a slot whose time is up as at rest; returns 1 while still running. */
int motion_settle(motion_t *m, motion_ms_t now);

/* Jumps to the end value at once. */
void motion_finish(motion_t *m);
void motion_finish_all(motion_t *const *slots, int n);

/* 1 while any of the n slots still runs at now (the timer must keep going). */
int motion_any_running(motion_t *const *slots, int n, motion_ms_t now);

/* Per-channel lerp of two 0x00XXYYZZ colours (any channel order: channels
 * are lerped in place), t clamped to [0, 1]; t = 0 gives a, t = 1 gives b
 * exactly. */
unsigned long motion_lerp_rgb(unsigned long a, unsigned long b, double t);

/* A repeating cycle (the indeterminate spinner): phase in [0, 1) of a period
 * of period_ms since start; 0 for now before start or period <= 0. */
double motion_cycle(motion_ms_t start, motion_ms_t now, int period_ms);

/* Frame number of a capped frame rate since start (fps > 0): a repaint is
 * needed only when it changes. -1 for now before start. */
long long motion_frame(motion_ms_t start, motion_ms_t now, int fps);

#endif
