// arcade.h - the arcade physics kernel shared by the 2D layer (physics2d.c) and r36::sim (ecs.cpp). Plain C on a
// small struct, no 2D layer or Flecs types: each caller copies its body in, calls the kernel, and copies the result
// out. The callers keep their own broad phase (which pairs to test) and their own reporting (callbacks, contacts).
#ifndef R36_ARCADE_H
#define R36_ARCADE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ArcadeSides {
    bool up, down, left, right;
} ArcadeSides;

typedef enum ArcadeSide { ARCADE_NONE, ARCADE_UP, ARCADE_DOWN, ARCADE_LEFT, ARCADE_RIGHT } ArcadeSide;

// A body: its position (x, y), and its box at (x + ox, y + oy) of size w x h. y grows downwards.
typedef struct ArcadeBody {
    float x, y;
    float ox, oy, w, h;
    float vx, vy, ax, ay;
    float dragX, dragY, maxVx, maxVy;   // drag only when there is no acceleration; max 0: no limit
    float bounce;
    bool immovable;
    ArcadeSides blocked;                // tiles and bounds
    ArcadeSides touching;               // other bodies
} ArcadeBody;

typedef struct ArcadeBox {
    float x, y, w, h;
} ArcadeBox;

ArcadeBox ArcadeBoxOf(const ArcadeBody *b);

// A tile layer to stop bodies: tile (col, row) is solid when solid(ctx, col, row).
typedef struct ArcadeTiles {
    float x, y, tileW, tileH;           // the layer's top-left and the tile size
    int cols, rows;
    bool (*solid)(void *ctx, int col, int row);
    void *ctx;
} ArcadeTiles;

// Whether a body that does not move this step (immovable and at rest) can be skipped.
bool ArcadeAtRest(const ArcadeBody *b);

// Velocity of one step: acceleration plus gravity (gx, gy: already 0 for bodies that gravity does not pull), drag,
// speed limits. Positions are moved by the caller, one axis at a time: x += vx * h, collide, y += vy * h, collide.
void ArcadeIntegrate(ArcadeBody *b, float gx, float gy, float h);

// The body moved `delta` along one axis: pushes it out of solid tiles, sets blocked, bounces the velocity. Returns
// the side that was stopped (ARCADE_NONE when nothing was hit).
ArcadeSide ArcadeCollideTiles(ArcadeBody *b, const ArcadeTiles *tiles, bool xAxis, float delta);

// Keeps the box inside bounds (x, y, w, h): pushes it back, sets blocked, bounces.
void ArcadeKeepInBounds(ArcadeBody *b, ArcadeBox bounds);

// The side of a on which it overlaps b (ARCADE_NONE when the boxes do not overlap): the axis where they overlap least.
ArcadeSide ArcadeContactSide(const ArcadeBody *a, const ArcadeBody *b);

// Pushes a and b apart after ArcadeContactSide said `side` for a (immovable bodies do not move; when both are
// immovable nothing happens), shares their velocities and sets touching.
void ArcadeSeparate(ArcadeBody *a, ArcadeBody *b, ArcadeSide side);

#ifdef __cplusplus
}
#endif
#endif
