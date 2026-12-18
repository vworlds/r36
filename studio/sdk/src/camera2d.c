// camera2d.c - the 2D layer: the camera: follow, bounds, shake, flash, fade.
// (r36_2d.h; the shared state is `W` in world2d_internal.h.)
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ------------------------------------------------------------------------------------------------ camera


void W2ResetCamera(void) {
    W.cam = (R36Camera){0, 0, 1, {0, 0, 0, 255}, true};
    W.followTarget = NULL;
    W.followLerpX = W.followLerpY = 1;
    W.followOffX = W.followOffY = W.deadW = W.deadH = 0;
    W.hasCamBounds = false;
    W.shakeLeft = W.flashLeft = W.fadeLeft = 0;
    W.fadeDir = 0;
    W.fadedOut = false;
}

R36Camera *R36MainCamera(void) { return &W.cam; }

void R36CameraFollowEx(R36Sprite *target, float lerpX, float lerpY, float offsetX, float offsetY) {
    W.followTarget = target;
    W.followLerpX = lerpX <= 0 ? 1 : fminf(lerpX, 1);
    W.followLerpY = lerpY <= 0 ? 1 : fminf(lerpY, 1);
    W.followOffX = offsetX;
    W.followOffY = offsetY;
}

void R36CameraFollow(R36Sprite *target, float lerp) { R36CameraFollowEx(target, lerp, lerp, 0, 0); }
void R36CameraDeadzone(float width, float height) { W.deadW = width; W.deadH = height; }

void R36CameraBounds(float x, float y, float width, float height) {
    W.hasCamBounds = width > 0 && height > 0;
    W.camBounds = (Rectangle){x, y, width, height};
}

void R36CameraShake(float seconds, float strength) {
    W.shakeLeft = W.shakeTime = seconds;
    W.shakeStrength = strength;
}

void R36CameraFlash(float seconds, Color color) {
    W.flashLeft = W.flashTime = seconds;
    W.flashColor = color;
}

void R36CameraFade(float seconds, Color color) {
    W.fadeLeft = W.fadeTime = fmaxf(seconds, 0.001f);
    W.fadeColor = color;
    W.fadeDir = 1;
}

void R36CameraFadeIn(float seconds, Color color) {
    W.fadeLeft = W.fadeTime = fmaxf(seconds, 0.001f);
    W.fadeColor = color;
    W.fadeDir = -1;
    W.fadedOut = false;
}


// screen = world * zoom + offset, for an object with these scroll factors
Vector2 W2ViewOffset(float sfX, float sfY) {
    float w = ViewW(), h = ViewH(), z = W.cam.zoom > 0 ? W.cam.zoom : 1;
    Vector2 o = {(-W.cam.x * sfX - w / 2) * z + w / 2 + W.shakeOffset.x, (-W.cam.y * sfY - h / 2) * z + h / 2 + W.shakeOffset.y};
    if (W.cam.roundPixels) {
        o.x = roundf(o.x);
        o.y = roundf(o.y);
    }
    return o;
}

Vector2 R36WorldToScreen(Vector2 p) {
    Vector2 o = W2ViewOffset(1, 1);
    float z = W.cam.zoom > 0 ? W.cam.zoom : 1;
    return (Vector2){p.x * z + o.x, p.y * z + o.y};
}

Vector2 R36ScreenToWorld(Vector2 p) {
    Vector2 o = W2ViewOffset(1, 1);
    float z = W.cam.zoom > 0 ? W.cam.zoom : 1;
    return (Vector2){(p.x - o.x) / z, (p.y - o.y) / z};
}

void W2StepCamera(float dt) {
    float w = ViewW(), h = ViewH(), z = W.cam.zoom > 0 ? W.cam.zoom : 1;
    if (W.followTarget && W.followTarget->active) {
        // Phaser: scroll = target - offset - half the view
        float tx = W.followTarget->x - W.followOffX - w / 2, ty = W.followTarget->y - W.followOffY - h / 2;
        if (W.deadW > 0 || W.deadH > 0) {   // only move when the target leaves the box around the centre
            float dx = tx - W.cam.x, dy = ty - W.cam.y;
            float hx = W.deadW / 2 / z, hy = W.deadH / 2 / z;
            tx = W.cam.x + (dx > hx ? dx - hx : dx < -hx ? dx + hx : 0);
            ty = W.cam.y + (dy > hy ? dy - hy : dy < -hy ? dy + hy : 0);
        }
        float kx = 1 - powf(1 - W.followLerpX, dt * 60), ky = 1 - powf(1 - W.followLerpY, dt * 60);
        if (W.followLerpX >= 1) kx = 1;
        if (W.followLerpY >= 1) ky = 1;
        W.cam.x += (tx - W.cam.x) * kx;
        W.cam.y += (ty - W.cam.y) * ky;
    }
    if (W.hasCamBounds) {   // the visible part (view / zoom, centred) stays inside the bounds
        float vw = w / z, vh = h / z, mx = (w - vw) / 2, my = (h - vh) / 2;
        float minX = W.camBounds.x - mx, maxX = W.camBounds.x + W.camBounds.width - vw - mx;
        float minY = W.camBounds.y - my, maxY = W.camBounds.y + W.camBounds.height - vh - my;
        W.cam.x = maxX < minX ? (minX + maxX) / 2 : fminf(fmaxf(W.cam.x, minX), maxX);
        W.cam.y = maxY < minY ? (minY + maxY) / 2 : fminf(fmaxf(W.cam.y, minY), maxY);
    }
    W.shakeOffset = (Vector2){0, 0};
    if (W.shakeLeft > 0) {
        W.shakeLeft -= dt;
        float k = W.shakeStrength * fmaxf(W.shakeLeft, 0) / fmaxf(W.shakeTime, 0.001f);
        W.shakeOffset = (Vector2){((float)GetRandomValue(-1000, 1000) / 1000) * k, ((float)GetRandomValue(-1000, 1000) / 1000) * k};
    }
    if (W.flashLeft > 0) W.flashLeft -= dt;
    if (W.fadeDir != 0) {
        W.fadeLeft -= dt;
        if (W.fadeLeft <= 0) {
            W.fadedOut = W.fadeDir > 0;
            W.fadeDir = 0;
        }
    }
}
