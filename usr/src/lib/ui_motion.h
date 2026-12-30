/*
 * ui_motion.h — M4KK1 design language: motion primitives
 *
 * M4KK1 4P1 - usr/src/lib/ui_motion.h
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * One small, dependency-free interpolation layer shared by the WM and
 * the apps.  No float, no libm: time is milliseconds from the caller's
 * clock, progress is 0..256 fixed point, and every easing curve maps
 * 0..256 to 0..256 (out_back may overshoot slightly, by design).
 *
 * The point of this header is FLEXIBILITY: a caller picks the curve,
 * the duration and the value range, and can run any number of motions
 * concurrently.  Nothing here decides WHAT animates — that stays with
 * the caller (window glide, opacity fade, dock lift, menu reveal).
 */
#ifndef _M4KK1_UI_MOTION_H_
#define _M4KK1_UI_MOTION_H_

/* ── Easing curves ── */
#define UA_EASE_LINEAR       0
#define UA_EASE_IN_QUAD      1
#define UA_EASE_OUT_CUBIC    2
#define UA_EASE_IN_OUT_QUAD  3
#define UA_EASE_OUT_BACK     4

/**
 * ua_ease - map fixed-point progress u (0..256) through a curve.
 * Returns 0..256, except UA_EASE_OUT_BACK which may reach ~268 near
 * the end (the overshoot that makes a window settle instead of stop).
 */
static int ua_ease(int ease, int u)
{
    int w;

    if (u < 0) u = 0;
    if (u > 256) u = 256;
    switch (ease) {
    case UA_EASE_IN_QUAD:
        return (u * u) / 256;
    case UA_EASE_OUT_CUBIC:
        w = 256 - u;
        return 256 - (w * w * w) / 65536;
    case UA_EASE_IN_OUT_QUAD:
        if (u < 128)
            return (u * u) / 128;
        w = 256 - u;
        return 256 - (w * w) / 128;
    case UA_EASE_OUT_BACK:
        w = u - 256;
        return 256 + (w * w * w) / 32768 + (w * w) / 256;
    case UA_EASE_LINEAR:
    default:
        return u;
    }
}

/* ── A running motion ── */
struct ua_motion {
    uint32_t start;      /* clock when the motion began */
    uint32_t duration;   /* total length in the same clock unit */
    int      from;
    int      to;
    int      ease;
    int      active;
};

/** ua_motion_begin - (re)start a motion. */
static void ua_motion_begin(struct ua_motion *m, int from, int to,
                            uint32_t now, uint32_t duration, int ease)
{
    m->start = now;
    m->duration = duration ? duration : 1;
    m->from = from;
    m->to = to;
    m->ease = ease;
    m->active = 1;
}

/** ua_motion_progress - eased fixed-point progress (0..256). */
static int ua_motion_progress(const struct ua_motion *m, uint32_t now)
{
    uint32_t k;

    if (!m->active)
        return 256;
    k = now - m->start;
    if (k >= m->duration)
        return 256;
    return ua_ease(m->ease, (int)((k * 256u) / m->duration));
}

/** ua_motion_value - eased value between from and to. */
static int ua_motion_value(const struct ua_motion *m, uint32_t now)
{
    int e = ua_motion_progress(m, now);
    return m->from + ((m->to - m->from) * e) / 256;
}

/** ua_motion_done - 1 once the motion has reached its end. */
static int ua_motion_done(const struct ua_motion *m, uint32_t now)
{
    return !m->active || (uint32_t)(now - m->start) >= m->duration;
}

#endif /* _M4KK1_UI_MOTION_H_ */
