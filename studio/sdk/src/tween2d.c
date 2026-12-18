// tween2d.c - the 2D layer: tweens and timers.
// (r36_2d.h; the shared state is `W` in world2d_internal.h.)
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ------------------------------------------------------------------------------------------------ tweens, timers

static float Ease(R36Ease e, float p) {
    const float c1 = 1.70158f, c3 = c1 + 1;
    switch (e) {
        case R36_EASE_SINE_IN: return 1 - cosf(p * PI / 2);
        case R36_EASE_SINE_OUT: return sinf(p * PI / 2);
        case R36_EASE_SINE_IN_OUT: return -(cosf(PI * p) - 1) / 2;
        case R36_EASE_QUAD_IN: return p * p;
        case R36_EASE_QUAD_OUT: return 1 - (1 - p) * (1 - p);
        case R36_EASE_QUAD_IN_OUT: return p < 0.5f ? 2 * p * p : 1 - powf(-2 * p + 2, 2) / 2;
        case R36_EASE_CUBIC_OUT: return 1 - powf(1 - p, 3);
        case R36_EASE_BACK_OUT: return 1 + c3 * powf(p - 1, 3) + c1 * powf(p - 1, 2);
        case R36_EASE_BOUNCE_OUT: {
            const float n = 7.5625f, d = 2.75f;
            if (p < 1 / d) return n * p * p;
            if (p < 2 / d) { p -= 1.5f / d; return n * p * p + 0.75f; }
            if (p < 2.5f / d) { p -= 2.25f / d; return n * p * p + 0.9375f; }
            p -= 2.625f / d;
            return n * p * p + 0.984375f;
        }
        case R36_EASE_ELASTIC_OUT:
            if (p <= 0 || p >= 1) return p;
            return powf(2, -10 * p) * sinf((p * 10 - 0.75f) * (2 * PI / 3)) + 1;
        default: return p;
    }
}

R36Tween *R36TweenTo(float *value, float to, float seconds, R36Ease ease) {
    if (!value) return NULL;
    for (int i = 0; W.anyDestroyed && i < W.objCount; i++) {   // a field of an object already destroyed: it would be freed under the tween
        const char *lo = (const char *)W.objs[i], *v = (const char *)value;
        if (HEADER(W.objs[i])->destroyed && v >= lo && v < lo + HEADER(W.objs[i])->size) {
            R36Log("2d: R36TweenTo: the object was destroyed; no tween made");
            return NULL;
        }
    }
    TweenImpl *t = calloc(1, sizeof *t);
    t->value = value;
    t->to = to;
    t->duration = fmaxf(seconds, 0.0001f);
    t->ease = ease;
    W.tweens = W2Grow(W.tweens, W.tweenCount, &W.tweenCap, sizeof(TweenImpl *));
    W.tweens[W.tweenCount++] = t;
    return &t->pub;
}

void R36StopTweens(const void *object) {
    if (!object) return;
    const char *lo = object, *hi = lo + sizeof(float);
    for (int i = 0; i < W.objCount; i++)   // a known object: every field of it
        if (W.objs[i] == object) {
            hi = lo + HEADER(W.objs[i])->size;
            break;
        }
    for (int i = 0; i < W.tweenCount; i++) {
        const char *v = (const char *)W.tweens[i]->value;
        if (v >= lo && v < hi) W.tweens[i]->dead = true;
    }
}

void W2StepTweens(float h) {
    for (int i = 0; i < W.tweenCount; i++) {
        TweenImpl *t = W.tweens[i];
        if (t->dead || (W.paused && !t->pub.ignorePause)) continue;
        float left = h;
        if (t->phase == 0) {
            t->pub.delay -= left;
            if (t->pub.delay > 0) continue;
            left = -t->pub.delay;
            t->from = *t->value;
            t->phase = 1;
            t->t = 0;
        }
        if (t->phase == 1 || t->phase == 3) {
            t->t += left;
            float p = fminf(t->t / t->duration, 1);
            float e = Ease(t->ease, p);
            *t->value = t->phase == 1 ? t->from + (t->to - t->from) * e : t->to + (t->from - t->to) * e;
            if (p < 1) continue;
            if (t->phase == 1) {
                t->phase = 2;
                t->holdLeft = t->pub.hold;
                continue;
            }
        }
        if (t->phase == 2) {
            t->holdLeft -= left;
            if (t->holdLeft > 0) continue;
            if (t->pub.yoyo) {
                t->phase = 3;
                t->t = 0;
                continue;
            }
        }
        // one round done (forward, hold, maybe back)
        if (t->pub.repeat != 0) {
            if (t->pub.repeat > 0) t->pub.repeat--;
            *t->value = t->from;
            t->phase = 1;
            t->t = 0;
            continue;
        }
        t->dead = true;
        if (t->pub.onComplete) t->pub.onComplete(t->pub.data);
    }
    int n = 0;
    for (int i = 0; i < W.tweenCount; i++) {
        if (W.tweens[i]->dead) free(W.tweens[i]);
        else W.tweens[n++] = W.tweens[i];
    }
    W.tweenCount = n;
}

static R36Timer *AddTimer(float seconds, bool repeat, void (*fn)(void *), void *data) {
    R36Timer *t = calloc(1, sizeof *t);
    t->left = t->interval = fmaxf(seconds, 0);
    t->repeat = repeat;
    t->fn = fn;
    t->data = data;
    W.timers = W2Grow(W.timers, W.timerCount, &W.timerCap, sizeof(R36Timer *));
    W.timers[W.timerCount++] = t;
    return t;
}

R36Timer *R36After(float seconds, void (*fn)(void *), void *data) { return AddTimer(seconds, false, fn, data); }
R36Timer *R36Every(float seconds, void (*fn)(void *), void *data) { return AddTimer(fmaxf(seconds, 0.001f), true, fn, data); }
void R36CancelTimer(R36Timer *t) { if (t) t->cancelled = true; }
void R36TimerIgnorePause(R36Timer *t, bool ignore) { if (t) t->ignorePause = ignore; }

void W2StepTimers(float h) {
    int count = W.timerCount;   // timers added by callbacks start next step
    for (int i = 0; i < count; i++) {
        R36Timer *t = W.timers[i];
        if (t->cancelled || (W.paused && !t->ignorePause)) continue;
        t->left -= h;
        while (t->left <= 0 && !t->cancelled) {
            if (t->fn) t->fn(t->data);
            if (!t->repeat) {
                t->cancelled = true;
                break;
            }
            t->left += t->interval;
        }
    }
    int n = 0;
    for (int i = 0; i < W.timerCount; i++) {
        if (W.timers[i]->cancelled) free(W.timers[i]);
        else W.timers[n++] = W.timers[i];
    }
    W.timerCount = n;
}
