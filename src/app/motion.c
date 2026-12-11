/*
 * TurkishDPI - the UI's motion clock (see motion.h). Pure C, no libm.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "motion.h"
#include "ui_tokens.h"

static double clamp01(double t) {
    if (!(t > 0.0)) return 0.0;   /* also NaN */
    if (t > 1.0) return 1.0;
    return t;
}

static double absd(double v) {
    return v < 0 ? -v : v;
}

/* one coordinate of the bezier with end points 0 and 1 */
static double bez(double p1, double p2, double t) {
    double u = 1.0 - t;
    return 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t;
}

static double bez_slope(double p1, double p2, double t) {
    double u = 1.0 - t;
    return 3.0 * u * u * p1 + 6.0 * u * t * (p2 - p1) + 3.0 * t * t * (1.0 - p2);
}

double motion_bezier(double x1, double y1, double x2, double y2, double x) {
    double t, lo = 0.0, hi = 1.0;
    x = clamp01(x);
    if (x == 0.0) return 0.0;
    if (x == 1.0) return 1.0;
    /* x(t) is monotonic for x1, x2 in [0, 1]: Newton from t = x, then
     * bisection if it does not converge */
    t = x;
    for (int i = 0; i < 8; i++) {
        double err = bez(x1, x2, t) - x, d = bez_slope(x1, x2, t);
        if (absd(err) < 1e-9) return bez(y1, y2, t);
        if (absd(d) < 1e-9) break;
        t -= err / d;
        if (t < 0.0 || t > 1.0) break;
    }
    t = x;
    for (int i = 0; i < 64; i++) {
        double v = bez(x1, x2, t);
        if (absd(v - x) < 1e-10) break;
        if (v < x) lo = t; else hi = t;
        t = (lo + hi) / 2.0;
    }
    return bez(y1, y2, t);
}

double motion_ease(motion_curve_t c, double t) {
    t = clamp01(t);
    if (t == 0.0 || t == 1.0) return t;
    switch (c) {
    case MOTION_OUT:
        return motion_bezier(TOK_MOTION_CURVE_OUT_X1, TOK_MOTION_CURVE_OUT_Y1, TOK_MOTION_CURVE_OUT_X2,
                             TOK_MOTION_CURVE_OUT_Y2, t);
    case MOTION_IN_OUT:
        return motion_bezier(TOK_MOTION_CURVE_IN_OUT_X1, TOK_MOTION_CURVE_IN_OUT_Y1, TOK_MOTION_CURVE_IN_OUT_X2,
                             TOK_MOTION_CURVE_IN_OUT_Y2, t);
    default:
        return t;
    }
}

void motion_start(motion_t *m, motion_ms_t now, int duration, motion_curve_t curve, double from, double to,
                  int instant) {
    m->start = now;
    m->duration = duration;
    m->curve = curve;
    m->from = from;
    m->to = to;
    m->running = !instant && duration > 0 && from != to;
}

void motion_set(motion_t *m, double v) {
    m->from = m->to = v;
    m->running = 0;
}

double motion_progress(const motion_t *m, motion_ms_t now) {
    motion_ms_t dt;
    if (!m->running || m->duration <= 0) return 1.0;
    if (now <= m->start) return 0.0;
    dt = now - m->start;
    if (dt >= (motion_ms_t)m->duration) return 1.0;
    return (double)dt / (double)m->duration;
}

double motion_value(const motion_t *m, motion_ms_t now) {
    double p = motion_progress(m, now);
    if (p >= 1.0) return m->to;           /* snaps exactly */
    return m->from + (m->to - m->from) * motion_ease(m->curve, p);
}

int motion_done(const motion_t *m, motion_ms_t now) {
    return motion_progress(m, now) >= 1.0;
}

int motion_settle(motion_t *m, motion_ms_t now) {
    if (m->running && motion_done(m, now)) m->running = 0;
    return m->running;
}

void motion_finish(motion_t *m) {
    m->running = 0;
}

void motion_finish_all(motion_t *const *slots, int n) {
    for (int i = 0; i < n; i++)
        if (slots[i]) motion_finish(slots[i]);
}

int motion_any_running(motion_t *const *slots, int n, motion_ms_t now) {
    int any = 0;
    for (int i = 0; i < n; i++)
        if (slots[i] && !motion_done(slots[i], now)) any = 1;
    return any;
}

unsigned long motion_lerp_rgb(unsigned long a, unsigned long b, double t) {
    unsigned long out = 0;
    t = clamp01(t);
    if (t == 0.0) return a & 0xFFFFFFUL;
    if (t == 1.0) return b & 0xFFFFFFUL;
    for (int sh = 0; sh <= 16; sh += 8) {
        double ca = (double)((a >> sh) & 0xFFUL), cb = (double)((b >> sh) & 0xFFUL);
        double v = ca + (cb - ca) * t + 0.5;
        unsigned long c = v <= 0.0 ? 0UL : v >= 255.0 ? 255UL : (unsigned long)v;
        out |= c << sh;
    }
    return out;
}

double motion_cycle(motion_ms_t start, motion_ms_t now, int period_ms) {
    if (period_ms <= 0 || now <= start) return 0.0;
    return (double)((now - start) % (motion_ms_t)period_ms) / (double)period_ms;
}

long long motion_frame(motion_ms_t start, motion_ms_t now, int fps) {
    if (now < start || fps <= 0) return -1;
    return (long long)((now - start) * fps / 1000);
}
