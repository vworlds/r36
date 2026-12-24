// actor.c - actors in the 2D layer (r36_character.h): sprites whose picture is composed every frame. The act machine here
// (what repeats, what plays once over it, layers, fallbacks) is shared by every kind (actor.h); characters, composed from
// their parts straight from the atlas, are here too, and skeletons are in skeleton.c. The game says where it is and what it
// does; how it gets drawn is private. Games without actors do not link it: objects2d.c and render2d.c reach it through
// W2Actor.
#include "actor.h"
#include "character.h"
#include "rlgl.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PERSON_W 12.0f   // the size of an actor, in art pixels: the person, without what it holds
#define PERSON_H 28.0f
#define REACH 90         // nothing is drawn further than this from the feet

typedef struct Actor {
    ActorCommon common;  // (first)
    R36Character character;
    // what to draw, back to front; made again when the character wears something else or turns round
    CharItem items[CHAR_MAX_ITEMS];
    int count;
    short wears[R36_SLOT_COUNT];
    bool turned;
} Actor;

static ActorCommon *ActorOf(const R36Sprite *s) { return s ? (ActorCommon *)((const SpriteImpl *)s)->actor : NULL; }

// ------------------------------------------------------------------------------------- what it does (every actor)

// A move the actor does not have: the nearest one it has.
static const char *const FALLBACKS[][2] = {
    {"run", "walk"}, {"walk", "fly"}, {"hurt_back", "hurt"}, {"rise_move", "rise"}, {"rise", "idle"}, {"fall", "idle"}, {"jump", "idle"}, {"land", "idle"},
    {"fly_back", "fly"}, {"fly_up", "fly"}, {"fly_down", "fly"}, {"fly", "idle"}, {"skill", "attack"},
};

static int Find(const ActorCommon *a, const char *name) {
    for (int tries = 0; name && tries < 4; tries++) {
        int clip = a->kind->find(a, name);
        if (clip >= 0) return clip;
        const char *next = NULL;
        for (size_t i = 0; i < sizeof FALLBACKS / sizeof FALLBACKS[0] && !next; i++)
            if (strcmp(FALLBACKS[i][0], name) == 0) next = FALLBACKS[i][1];
        name = next;
    }
    return -1;
}

int R36InternalActorNow(const ActorCommon *a, int layer) { return a->layer[layer].once >= 0 ? a->layer[layer].once : a->layer[layer].act; }

static int Top(const ActorCommon *a) {   // the highest layer doing something: what the actor is doing, for the game
    for (int l = ACT_LAYERS - 1; l >= 0; l--)
        if (R36InternalActorNow(a, l) >= 0) return l;
    return -1;
}

static void Name(SpriteImpl *s, const ActorCommon *a) {
    int l = Top(a);
    s->pub.anim = l >= 0 ? a->kind->clip(a, R36InternalActorNow(a, l)).name : "";
}

static void Play(SpriteImpl *s, const char *name) {
    ActorCommon *a = (ActorCommon *)s->actor;
    int clip = Find(a, name);
    if (clip < 0) {
        R36Log("actor: there is no move '%s'", name ? name : "(null)");
        return;
    }
    ActClip c = a->kind->clip(a, clip);
    Acting *l = &a->layer[c.layer];
    if (c.loop) {
        if (clip == l->act) return;
        l->act = clip;
        if (l->once >= 0) return;   // it starts when that one ends
    } else {
        if (clip == l->once || (l->once >= 0 && a->kind->clip(a, l->once).stays && strcmp(c.name, "death") != 0)) return;
        l->once = clip;
        s->animDone = false;
        a->onceLayer = c.layer;
    }
    l->time = 0;
    Name(s, a);
}

static void Update(SpriteImpl *s, float dt) {
    ActorCommon *a = (ActorCommon *)s->actor;
    bool ended = false;
    for (int i = 0; i < ACT_LAYERS; i++) {
        Acting *l = &a->layer[i];
        l->time += dt * a->speed;
        if (l->once < 0) continue;
        ActClip c = a->kind->clip(a, l->once);
        if (l->time < c.seconds) continue;
        if (i == a->onceLayer) s->animDone = true;
        if (c.stays) continue;
        l->once = -1;
        l->time = 0;
        ended = true;
    }
    if (ended) Name(s, a);
}

void R36InternalActorStart(SpriteImpl *s, ActorCommon *a, const ActorKind *kind, W2Actor base) {
    base.play = Play;
    base.update = Update;
    a->base = base;
    a->kind = kind;
    a->speed = 1;
    for (int l = 0; l < ACT_LAYERS; l++) a->layer[l] = (Acting){a->start[l], -1, 0};
    s->actor = &a->base;
    Name(s, a);
}

void R36Act(R36Sprite *s, const char *what) {
    if (s) R36Play(s, what);   // (which calls Play for actors)
}

void R36StopAct(R36Sprite *s) {
    ActorCommon *a = ActorOf(s);
    if (!a) return;
    for (int l = 0; l < ACT_LAYERS; l++) a->layer[l] = (Acting){a->start[l], -1, 0};
    ((SpriteImpl *)s)->animDone = false;
    Name((SpriteImpl *)s, a);
}

float R36ActTime(const R36Sprite *s) {
    const ActorCommon *a = ActorOf(s);
    int l = a ? Top(a) : -1;
    if (l < 0) return 0;
    return fminf(a->layer[l].time, a->layer[l].once >= 0 ? a->kind->clip(a, a->layer[l].once).seconds : 1e9f);
}

void R36SetActSpeed(R36Sprite *s, float speed) {
    if (ActorOf(s)) ActorOf(s)->speed = speed > 0 ? speed : 0;
}

void R36SetActorSkin(R36Sprite *s, const char *skin) { R36InternalSetSkeletonSkin(s, skin); }

// ------------------------------------------------------------------------------------------------- characters

static int CharacterFind(const ActorCommon *a, const char *name) {
    (void)a;
    return R36InternalClip(name);
}

static ActClip CharacterClip(const ActorCommon *a, int clip) {
    const Clip *c = R36InternalClipData(clip);
    float seconds = R36InternalClipData(R36InternalClipFor(&((const Actor *)a)->character, clip))->seconds;
    return (ActClip){c->name, seconds, c->loop, c->stays, 0};
}

static const ActorKind CHARACTER = {CharacterFind, CharacterClip};

// ---------------------------------------------------------------------------------------------------------- drawing

static Texture2D atlas;    // as character.c's, premultiplied like all the 2D layer draws
static int atlasVersion;
static Shader seeThrough;  // leaves out the empty pixels, so that they do not hide what is behind them

static void CloseActors(void) {   // the window is about to close
    if (atlas.id) UnloadTexture(atlas);
    if (seeThrough.id) UnloadShader(seeThrough);
    atlas = (Texture2D){0};
    seeThrough = (Shader){0};
}

static void Prepare(void) {
    if (atlas.id) {   // the game loaded more parts
        rlDrawRenderBatchActive();
        UnloadTexture(atlas);
    }
    atlasVersion = R36InternalCharacterAtlasVersion();
    Image img = R36InternalCharacterAtlas();
    ImageAlphaPremultiply(&img);
    atlas = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(atlas, TEXTURE_FILTER_POINT);
    if (seeThrough.id) return;
#if defined(R36_TARGET_DESKTOP)
#define GLSL "#version 330\n"
#else
#define GLSL "#version 300 es\nprecision highp float;\n"
#endif
    seeThrough = LoadShaderFromMemory(
        GLSL "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;\n"
        "uniform mat4 mvp; out vec2 uv; out vec4 color;\n"
        "void main() { uv = vertexTexCoord; color = vertexColor; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n",
        GLSL "in vec2 uv; in vec4 color; uniform sampler2D texture0; out vec4 finalColor;\n"
        "void main() { vec4 t = texture(texture0, uv); if (t.a < 0.1) discard; finalColor = t * color; }\n");
    R36InternalOnClose(CloseActors);
}

static void Draw(const SpriteImpl *s, float z, float room) {
    const R36Sprite *o = &s->pub;
    Actor *a = (Actor *)s->actor;
    int now = R36InternalActorNow(&a->common, 0);
    Vector2 off = W2ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float zoom = W.cam.zoom > 0 ? W.cam.zoom : 1, sx = fabsf(o->scaleX) * zoom, sy = fabsf(o->scaleY) * zoom;
    float x = o->x * zoom + off.x, y = o->y * zoom + off.y, reach = REACH * fmaxf(sx, sy);
    if (x < -reach || y < -reach || x > ViewW() + reach || y > ViewH() + reach) return;
    if (!atlas.id || atlasVersion != R36InternalCharacterAtlasVersion()) Prepare();

    bool turned = o->flipX != (o->scaleX < 0), upsideDown = o->flipY != (o->scaleY < 0);
    if (!a->count || turned != a->turned || memcmp(a->wears, a->character.parts, sizeof a->wears) != 0) {
        a->count = R36InternalCharacterItems(&a->character, turned, a->items);
        memcpy(a->wears, a->character.parts, sizeof a->wears);
        a->turned = turned;
    }
    CharQuad quads[CHAR_MAX_ITEMS];
    R36InternalCharacterQuads(&a->character, a->items, a->count, R36InternalClipFor(&a->character, now), a->common.layer[0].time, turned, quads);

    // Its parts overlap: see-through, they would show through each other. So those characters are drawn front to back,
    // each part a little deeper than the one before, and every pixel keeps only the part in front.
    bool ghost = o->alpha < 1 || o->tint.a < 255 || o->blend != R36_BLEND_NORMAL;
    if (ghost) {
        BeginShaderMode(seeThrough);
        rlDrawRenderBatchActive();
        rlEnableDepthMask();
    }
    float turn = o->angle * DEG2RAD, co = o->angle != 0 ? cosf(turn) : 1, si = o->angle != 0 ? sinf(turn) : 0;
    float dx = (0.5f - o->originX) * PERSON_W, dy = (1 - o->originY) * PERSON_H;
    for (int k = 0; k < a->count; k++) {
        const CharQuad *q = &quads[ghost ? a->count - 1 - k : k];
        Vector2 p[4], uv[4];
        for (int i = 0; i < 4; i++) {
            int from = upsideDown ? 3 - i : i;   // (keeps the corners' direction: the GPU skips quads seen from behind)
            float px = (q->p[from].x + dx) * sx, py = ((upsideDown ? -PERSON_H - q->p[from].y : q->p[from].y) + dy) * sy;
            p[i] = (Vector2){x + px * co - py * si, y + px * si + py * co};
            uv[i] = (Vector2){q->uv[from].x / (float)atlas.width, q->uv[from].y / (float)atlas.height};
        }
        W2QuadUV(atlas.id, p, uv, ghost ? z - room * (float)k / (CHAR_MAX_ITEMS + 1) : z, Premul(ColorTint(q->tint, o->tint), o->alpha));
    }
    if (ghost) {
        rlDrawRenderBatchActive();
        rlDisableDepthMask();
        EndShaderMode();
    }
}

R36Sprite *R36AddActor(float x, float y, const char *path) {
    R36Sprite *skeleton = path ? R36InternalAddSkeleton(x, y, path) : NULL;
    if (skeleton) return skeleton;
    SpriteImpl *s = (SpriteImpl *)R36AddSprite(x, y, NULL);
    Actor *a = calloc(1, sizeof *a);   // (freed with the sprite)
    if (!path || !R36LoadCharacter(&a->character, path)) a->character = R36NewCharacter();
    for (int l = 1; l < ACT_LAYERS; l++) a->common.start[l] = -1;   // (layer 0: clip 0, "idle")
    R36InternalActorStart(s, &a->common, &CHARACTER, (W2Actor){PERSON_W, PERSON_H, NULL, NULL, Draw});
    s->pub.character = &a->character;
    s->pub.originY = 1;
    s->pub.scaleX = s->pub.scaleY = R36InternalPixelArt() ? 1 : 3;
    return &s->pub;
}
