// actor.c - characters in the 2D layer (r36_character.h): a sprite whose picture is composed from the character's parts
// every frame, straight from the atlas. The game says where it is and what it does; how it gets drawn is private to this
// file and character.c. Games without actors do not link it: objects2d.c and render2d.c reach it through W2Actor.
#include "character.h"
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdlib.h>

#define PERSON_W 12.0f   // the size of an actor, in art pixels: the person, without what it holds
#define PERSON_H 28.0f
#define REACH 90         // nothing is drawn further than this from the feet

typedef struct Actor {
    W2Actor base;
    R36Character character;
    int act, once;       // animations: the one that repeats, and the one that plays over it (-1: none)
    float time, speed;
    // what to draw, back to front; made again when the character wears something else or turns round
    CharItem items[CHAR_MAX_ITEMS];
    int count;
    short wears[R36_SLOT_COUNT];
    bool turned;
} Actor;

static Actor *ActorOf(const R36Sprite *s) { return s ? (Actor *)((const SpriteImpl *)s)->actor : NULL; }

// ------------------------------------------------------------------------------------------------------ what it does

static int Now(const Actor *a) { return a->once >= 0 ? a->once : a->act; }
static float Seconds(const Actor *a) { return R36InternalClipData(R36InternalClipFor(&a->character, Now(a)))->seconds; }

static void Act(SpriteImpl *s, const char *name) {
    Actor *a = (Actor *)s->actor;
    int clip = R36InternalClip(name);
    if (clip < 0) {
        R36Log("character: there is no animation '%s'", name ? name : "(null)");
        return;
    }
    if (R36InternalClipData(clip)->loop) {
        if (clip == a->act) return;
        a->act = clip;
        if (a->once >= 0) return;   // it starts when that one ends
    } else {
        if (clip == a->once || (a->once >= 0 && R36InternalClipData(a->once)->stays && strcmp(name, "death") != 0)) return;
        a->once = clip;
        s->animDone = false;
    }
    a->time = 0;
    s->pub.anim = R36InternalClipData(Now(a))->name;
}

static void Update(SpriteImpl *s, float dt) {
    Actor *a = (Actor *)s->actor;
    a->time += dt * a->speed;
    if (a->once < 0 || a->time < Seconds(a)) return;
    s->animDone = true;
    if (R36InternalClipData(a->once)->stays) return;
    a->once = -1;
    a->time = 0;
    s->pub.anim = R36InternalClipData(a->act)->name;
}

void R36Act(R36Sprite *s, const char *what) {
    if (s) R36Play(s, what);   // (which calls Act for actors)
}

void R36StopAct(R36Sprite *s) {
    Actor *a = ActorOf(s);
    if (!a) return;
    a->once = -1;
    a->act = 0;
    a->time = 0;
    ((SpriteImpl *)s)->animDone = false;
    s->anim = R36InternalClipData(0)->name;
}

float R36ActTime(const R36Sprite *s) { return ActorOf(s) ? fminf(ActorOf(s)->time, ActorOf(s)->once >= 0 ? Seconds(ActorOf(s)) : 1e9f) : 0; }

void R36SetActSpeed(R36Sprite *s, float speed) {
    if (ActorOf(s)) ActorOf(s)->speed = speed > 0 ? speed : 0;
}

// ---------------------------------------------------------------------------------------------------------- drawing

static Texture2D atlas;    // as character.c's, premultiplied like all the 2D layer draws
static Shader seeThrough;  // leaves out the empty pixels, so that they do not hide what is behind them

static void CloseActors(void) {   // the window is about to close
    if (atlas.id) UnloadTexture(atlas);
    if (seeThrough.id) UnloadShader(seeThrough);
    atlas = (Texture2D){0};
    seeThrough = (Shader){0};
}

static void Prepare(void) {
    Image img = R36InternalCharacterAtlas();
    ImageAlphaPremultiply(&img);
    atlas = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(atlas, TEXTURE_FILTER_POINT);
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
    Vector2 off = W2ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float zoom = W.cam.zoom > 0 ? W.cam.zoom : 1, sx = fabsf(o->scaleX) * zoom, sy = fabsf(o->scaleY) * zoom;
    float x = o->x * zoom + off.x, y = o->y * zoom + off.y, reach = REACH * fmaxf(sx, sy);
    if (x < -reach || y < -reach || x > ViewW() + reach || y > ViewH() + reach) return;
    if (!atlas.id) Prepare();

    bool turned = o->flipX != (o->scaleX < 0), upsideDown = o->flipY != (o->scaleY < 0);
    if (!a->count || turned != a->turned || memcmp(a->wears, a->character.parts, sizeof a->wears) != 0) {
        a->count = R36InternalCharacterItems(&a->character, turned, a->items);
        memcpy(a->wears, a->character.parts, sizeof a->wears);
        a->turned = turned;
    }
    CharQuad quads[CHAR_MAX_ITEMS];
    R36InternalCharacterQuads(&a->character, a->items, a->count, R36InternalClipFor(&a->character, Now(a)), a->time, turned, quads);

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
    SpriteImpl *s = (SpriteImpl *)R36AddSprite(x, y, NULL);
    Actor *a = calloc(1, sizeof *a);   // (freed with the sprite)
    a->base = (W2Actor){PERSON_W, PERSON_H, Act, Update, Draw};
    a->once = -1;
    a->speed = 1;
    if (!path || !R36LoadCharacter(&a->character, path)) a->character = R36NewCharacter();
    s->actor = &a->base;
    s->pub.character = &a->character;
    s->pub.originY = 1;
    s->pub.scaleX = s->pub.scaleY = R36InternalPixelArt() ? 1 : 3;
    s->pub.anim = R36InternalClipData(0)->name;
    return &s->pub;
}
