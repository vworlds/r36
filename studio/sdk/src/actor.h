// actor.h - what every actor shares (actor.c): the act machine. Characters (actor.c) and skeletons (skeleton.c) are its two
// kinds: each says how to find a move by name and what that move is like; saying a move, its end and its layers are here.
// Not part of the public API.
#ifndef R36_ACTOR_INTERNAL_H
#define R36_ACTOR_INTERNAL_H

#include "world2d_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ACT_LAYERS 4   // moves on different layers play at the same time (wings flap on one, it walks on another)

typedef struct ActClip {
    const char *name;
    float seconds;
    bool loop, stays;   // loop: goes on until another is said; stays: when it ends it keeps its last pose (death)
    int layer;
} ActClip;

struct ActorCommon;
typedef struct ActorKind {
    int (*find)(const struct ActorCommon *a, const char *name);   // the move's number, -1: there is none
    ActClip (*clip)(const struct ActorCommon *a, int clip);
} ActorKind;

typedef struct Acting { int act, once; float time; } Acting;   // one layer: what repeats, what plays once over it (-1: none)

typedef struct ActorCommon {
    W2Actor base;   // (first: the 2D layer only knows this)
    const ActorKind *kind;
    float speed;
    int start[ACT_LAYERS];   // what each layer repeats when it is made and after R36StopAct (-1: nothing)
    Acting layer[ACT_LAYERS];
    int onceLayer;           // the layer of the last move said that plays once (R36AnimDone)
} ActorCommon;

// Sets up the act machine (base: the sizes and the drawing; its play and update are the machine's) and starts the moves.
void R36InternalActorStart(struct SpriteImpl *s, ActorCommon *a, const ActorKind *kind, W2Actor base);
int R36InternalActorNow(const ActorCommon *a, int layer);   // the move playing on that layer (-1: none)

// Skeleton actors (skeleton.c). NULL: path is not a skeleton file (a broken one is logged).
R36Sprite *R36InternalAddSkeleton(float x, float y, const char *path);
void R36InternalSetSkeletonSkin(R36Sprite *s, const char *skin);
// Tests: the mesh's vertices now, in art pixels from the feet (before scale and turning); the count, -1: not a skeleton.
int R36InternalSkeletonPose(const R36Sprite *s, Vector2 *out, int max);
// Tests: the pieces in the order they are drawn now, back to front; the count, -1: not a skeleton.
int R36InternalSkeletonOrder(const R36Sprite *s, int *out, int max);
const char *R36InternalSkeletonImage(const R36Sprite *s);   // the picture it is drawn with (NULL: not a skeleton)

#ifdef __cplusplus
}
#endif

#endif
