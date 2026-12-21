// skeleton.c - skeleton actors (r36_character.h): a picture cut into a mesh of triangles whose corners follow bones, and
// moves that turn, move and stretch the bones over time. One JSON file (type "r36-skeleton", described in
// `r36 docs characters`) holds the bones, the mesh and the moves; the pictures sit beside it. actor.c makes the actor and
// plays its moves; here they are read, posed and drawn. Bones are 2D: each is moved, turned (degrees, clockwise on screen,
// y down) and stretched (sx, sy: negative mirrors, 0 hides) from its parent.
#include "actor.h"
#include "cJSON.h"
#include "rlgl.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BONES 255
#define MAX_MODELS 32
#define MAX_INFLUENCES 8   // bones a vertex follows

typedef struct Bone { int parent; float rest[5]; } Bone;   // rest: x, y, angle, sx, sy (relative to the parent)
typedef struct Key { float t, v; bool step; } Key;
typedef struct Track { int bone, channel, first, count; } Track;   // keys[first .. first + count)
typedef struct OrderKey { float t; int first; } OrderKey;          // orderValues[first .. first + pieceCount)
typedef struct Move {
    char *name;
    float seconds;
    bool loop, stays;
    int layer, firstTrack, trackCount, firstOrder, orderCount;
} Move;
typedef struct Influence { int bone; float x, y, w; } Influence;
typedef struct Vertex { float u, v; int first, count; } Vertex;
typedef struct Look { char *name, *path; Texture2D texture; bool failed; } Look;

typedef struct Rig {
    char *path;
    Bone *bones;
    int boneCount;
    Vertex *vertices;
    int vertexCount;
    Influence *influences;
    int *triangles, triangleCount;   // three vertices each
    int (*pieces)[2], pieceCount;    // first triangle, count; the rest order, back to front
    Move *moves;
    int moveCount;
    Track *tracks;
    Key *keys;
    OrderKey *orders;
    int *orderValues;
    Look *skins;
    int skinCount;
    int start[ACT_LAYERS];
    float width, height, reach;      // its size standing (art pixels), and how far from the feet it may ever draw
    // On the GPU (the drawing): the picture's coordinates and the triangles stay there; each creature of this kind
    // writes its corners and draws them in one go. meshOrder: the piece order its triangles are in now.
    Mesh mesh;
    Material material;
    int meshW, meshH;                // the size of the picture its coordinates were made for
    const int *meshOrder;
    bool meshFailed;
} Rig;

typedef struct SkeletonActor {
    ActorCommon common;   // (first)
    const Rig *model;
    int skin;
    Vector2 at[];         // the vertices now (drawing)
} SkeletonActor;

static Rig *models[MAX_MODELS];
static int modelCount;

static const char *const CHANNELS[5] = {"x", "y", "angle", "sx", "sy"};

static void *Grow(void *array, int count, int *capacity, size_t item) {
    if (count < *capacity) return array;
    *capacity = *capacity ? *capacity * 2 : 64;
    return realloc(array, (size_t)*capacity * item);
}

static char *Copy(const char *text) {
    size_t n = strlen(text) + 1;
    return memcpy(malloc(n), text, n);
}

static char *Beside(const char *file, const char *name) {   // a path relative to the folder of file
    const char *slash = strrchr(file, '/');
    size_t dir = slash ? (size_t)(slash - file + 1) : 0, n = strlen(name);
    char *out = malloc(dir + n + 1);
    memcpy(out, file, dir);
    memcpy(out + dir, name, n + 1);
    return out;
}

static float Number(const cJSON *from, const char *name, float otherwise) {
    const cJSON *n = cJSON_GetObjectItem(from, name);
    return cJSON_IsNumber(n) ? (float)n->valuedouble : otherwise;
}

static void Free(Rig *m) {
    if (!m) return;
    for (int i = 0; i < m->moveCount; i++) free(m->moves[i].name);
    for (int i = 0; i < m->skinCount; i++) {
        free(m->skins[i].name);
        free(m->skins[i].path);
    }
    free(m->path), free(m->bones), free(m->vertices), free(m->influences), free(m->triangles), free(m->pieces);
    free(m->moves), free(m->tracks), free(m->keys), free(m->orders), free(m->orderValues), free(m->skins);
    free(m);
}

// ------------------------------------------------------------------------------------------------------ the pose

typedef struct Affine { float a, b, c, d, x, y; } Affine;   // x' = a*x + c*y + x0, y' = b*x + d*y + y0

static float ValueAt(const Key *k, int n, float t) {
    if (t <= k[0].t) return k[0].v;
    if (t >= k[n - 1].t) return k[n - 1].v;
    int lo = 0, hi = n - 1;   // k[lo].t <= t < k[hi].t
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (k[mid].t <= t) lo = mid;
        else hi = mid;
    }
    if (k[lo].step) return k[lo].v;
    float u = (t - k[lo].t) / fmaxf(k[hi].t - k[lo].t, 1e-6f);
    return k[lo].v + (k[hi].v - k[lo].v) * u;
}

static float MoveTime(const Move *m, float time) {
    if (m->loop) return m->seconds > 0 ? fmodf(time, m->seconds) : 0;
    return fminf(time, m->seconds);
}

// Where every bone is now: the rest pose, then each layer's move from the lowest up (a higher one wins what it keys).
static void Pose(const SkeletonActor *a, Affine *world) {
    const Rig *m = a->model;
    float local[MAX_BONES][5];
    for (int i = 0; i < m->boneCount; i++) memcpy(local[i], m->bones[i].rest, sizeof local[i]);
    for (int l = 0; l < ACT_LAYERS; l++) {
        int now = R36InternalActorNow(&a->common, l);
        if (now < 0) continue;
        const Move *mv = &m->moves[now];
        float t = MoveTime(mv, a->common.layer[l].time);
        for (int i = 0; i < mv->trackCount; i++) {
            const Track *tr = &m->tracks[mv->firstTrack + i];
            local[tr->bone][tr->channel] = ValueAt(&m->keys[tr->first], tr->count, t);
        }
    }
    for (int i = 0; i < m->boneCount; i++) {
        const float *v = local[i];
        float co = cosf(v[2] * DEG2RAD), si = sinf(v[2] * DEG2RAD);
        Affine l = {co * v[3], si * v[3], -si * v[4], co * v[4], v[0], v[1]};
        if (m->bones[i].parent < 0) {
            world[i] = l;
            continue;
        }
        const Affine p = world[m->bones[i].parent];
        world[i] = (Affine){p.a * l.a + p.c * l.b, p.b * l.a + p.d * l.b, p.a * l.c + p.c * l.d, p.b * l.c + p.d * l.d,
                            p.a * l.x + p.c * l.y + p.x, p.b * l.x + p.d * l.y + p.y};
    }
}

static void SkinMesh(const Rig *m, const Affine *world, Vector2 *out) {
    for (int i = 0; i < m->vertexCount; i++) {
        const Vertex *v = &m->vertices[i];
        float x = 0, y = 0;
        for (int k = 0; k < v->count; k++) {
            const Influence *f = &m->influences[v->first + k];
            const Affine *b = &world[f->bone];
            x += f->w * (b->a * f->x + b->c * f->y + b->x);
            y += f->w * (b->b * f->x + b->d * f->y + b->y);
        }
        out[i] = (Vector2){x, y};
    }
}

// The pieces' order now (NULL: the rest order): the highest layer whose move changes it says it.
static const int *Order(const SkeletonActor *a) {
    const Rig *m = a->model;
    for (int l = ACT_LAYERS - 1; l >= 0; l--) {
        int now = R36InternalActorNow(&a->common, l);
        if (now < 0 || !m->moves[now].orderCount) continue;
        const Move *mv = &m->moves[now];
        float t = MoveTime(mv, a->common.layer[l].time);
        const int *order = NULL;
        for (int k = 0; k < mv->orderCount && m->orders[mv->firstOrder + k].t <= t; k++)
            order = &m->orderValues[m->orders[mv->firstOrder + k].first];
        return order;
    }
    return NULL;
}

// ------------------------------------------------------------------------------------------------------- reading

static bool Fail(const char *path, const char *why) {
    R36Log("skeleton: %s: %s", path, why);
    return false;
}

static int BoneIndex(const Rig *m, const cJSON *bones, const char *name) {
    int i = 0;
    const cJSON *b;
    cJSON_ArrayForEach(b, bones) {
        if (i >= m->boneCount) break;
        const cJSON *n = cJSON_GetObjectItem(b, "name");
        if (cJSON_IsString(n) && strcmp(n->valuestring, name) == 0) return i;
        i++;
    }
    return -1;
}

static bool ReadBones(Rig *m, const cJSON *bones) {
    int n = cJSON_GetArraySize(bones);
    if (!cJSON_IsArray(bones) || n < 1 || n > MAX_BONES) return Fail(m->path, "needs \"bones\" (1 to 255)");
    m->bones = calloc((size_t)n, sizeof *m->bones);
    const cJSON *b;
    cJSON_ArrayForEach(b, bones) {
        Bone *bone = &m->bones[m->boneCount];
        const cJSON *parent = cJSON_GetObjectItem(b, "parent");
        bone->parent = cJSON_IsString(parent) ? BoneIndex(m, bones, parent->valuestring) : -1;
        if (cJSON_IsString(parent) && bone->parent < 0) return Fail(m->path, "a bone's parent must come before it");
        float rest[5] = {Number(b, "x", 0), Number(b, "y", 0), Number(b, "angle", 0), Number(b, "sx", 1), Number(b, "sy", 1)};
        memcpy(bone->rest, rest, sizeof rest);
        m->boneCount++;
    }
    return true;
}

static bool ReadMesh(Rig *m, const cJSON *mesh) {
    const cJSON *vertices = cJSON_GetObjectItem(mesh, "vertices"), *triangles = cJSON_GetObjectItem(mesh, "triangles");
    int nv = cJSON_GetArraySize(vertices), nt = cJSON_GetArraySize(triangles);
    if (!cJSON_IsArray(vertices) || !cJSON_IsArray(triangles) || nv < 3 || nt < 3 || nt % 3)
        return Fail(m->path, "needs a \"mesh\" with \"vertices\" and \"triangles\" (three vertices each)");
    m->vertices = calloc((size_t)nv, sizeof *m->vertices);
    int capacity = 0, used = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, vertices) {
        int size = cJSON_GetArraySize(v), n = size >= 3 ? cJSON_GetArrayItem(v, 2)->valueint : 0;
        if (!cJSON_IsArray(v) || n < 1 || n > MAX_INFLUENCES || size != 3 + 4 * n)
            return Fail(m->path, "a vertex is u, v, n and then n times bone, x, y, weight");
        Vertex *out = &m->vertices[m->vertexCount++];
        out->u = (float)cJSON_GetArrayItem(v, 0)->valuedouble;
        out->v = (float)cJSON_GetArrayItem(v, 1)->valuedouble;
        out->first = used;
        out->count = n;
        float total = 0;
        for (int k = 0; k < n; k++) {
            m->influences = Grow(m->influences, used, &capacity, sizeof *m->influences);
            Influence *f = &m->influences[used++];
            f->bone = cJSON_GetArrayItem(v, 3 + 4 * k)->valueint;
            f->x = (float)cJSON_GetArrayItem(v, 4 + 4 * k)->valuedouble;
            f->y = (float)cJSON_GetArrayItem(v, 5 + 4 * k)->valuedouble;
            f->w = (float)cJSON_GetArrayItem(v, 6 + 4 * k)->valuedouble;
            if (f->bone < 0 || f->bone >= m->boneCount) return Fail(m->path, "a vertex follows a bone that is not there");
            total += f->w;
        }
        if (total > 0)
            for (int k = 0; k < n; k++) m->influences[used - n + k].w /= total;   // (they add up to 1)
    }
    m->triangles = malloc(sizeof(int) * (size_t)nt);
    m->triangleCount = nt / 3;
    int i = 0;
    const cJSON *t;
    cJSON_ArrayForEach(t, triangles) {
        m->triangles[i] = t->valueint;
        if (!cJSON_IsNumber(t) || t->valueint < 0 || t->valueint >= nv) return Fail(m->path, "a triangle's vertex is not there");
        i++;
    }
    const cJSON *pieces = cJSON_GetObjectItem(mesh, "pieces"), *p;
    int np = cJSON_IsArray(pieces) ? cJSON_GetArraySize(pieces) : 0;
    m->pieces = malloc(sizeof *m->pieces * (size_t)(np ? np : 1));
    if (!np) {
        m->pieces[0][0] = 0, m->pieces[0][1] = m->triangleCount, m->pieceCount = 1;
        return true;
    }
    cJSON_ArrayForEach(p, pieces) {
        int first = cJSON_GetArrayItem(p, 0) ? cJSON_GetArrayItem(p, 0)->valueint : -1;
        int count = cJSON_GetArrayItem(p, 1) ? cJSON_GetArrayItem(p, 1)->valueint : -1;
        if (cJSON_GetArraySize(p) != 2 || first < 0 || count < 0 || first + count > m->triangleCount)
            return Fail(m->path, "a piece is [first triangle, count], within the triangles");
        m->pieces[m->pieceCount][0] = first, m->pieces[m->pieceCount][1] = count, m->pieceCount++;
    }
    return true;
}

static bool ReadKeys(Rig *m, const cJSON *keys, int *capacity, int *used, Track *track) {
    int n = cJSON_GetArraySize(keys);
    if (!cJSON_IsArray(keys) || n < 1) return false;
    track->first = *used;
    track->count = n;
    float last = -1;
    const cJSON *k;
    cJSON_ArrayForEach(k, keys) {
        const cJSON *t = cJSON_GetArrayItem(k, 0), *v = cJSON_GetArrayItem(k, 1), *how = cJSON_GetArrayItem(k, 2);
        if (!cJSON_IsNumber(t) || !cJSON_IsNumber(v) || t->valuedouble < last) return false;
        m->keys = Grow(m->keys, *used, capacity, sizeof *m->keys);
        m->keys[(*used)++] = (Key){(float)t->valuedouble, (float)v->valuedouble, cJSON_IsString(how) && strcmp(how->valuestring, "step") == 0};
        last = (float)t->valuedouble;
    }
    return true;
}

static bool ReadMoves(Rig *m, const cJSON *moves, const cJSON *bones) {
    int n = cJSON_GetArraySize(moves);
    if (!cJSON_IsObject(moves) || n < 1) return Fail(m->path, "needs \"clips\", its moves");
    m->moves = calloc((size_t)n, sizeof *m->moves);
    int trackCap = 0, tracks = 0, keyCap = 0, keys = 0, orderCap = 0, orders = 0, valueCap = 0, values = 0;
    const cJSON *json;
    cJSON_ArrayForEach(json, moves) {
        Move *mv = &m->moves[m->moveCount];
        mv->name = Copy(json->string);
        m->moveCount++;   // (counted now: freed if it is broken)
        mv->seconds = Number(json, "seconds", 0);
        mv->loop = cJSON_IsTrue(cJSON_GetObjectItem(json, "repeat"));
        mv->stays = cJSON_IsTrue(cJSON_GetObjectItem(json, "stay")) || cJSON_IsTrue(cJSON_GetObjectItem(json, "stays")) ||
                    strcmp(mv->name, "death") == 0;
        mv->layer = (int)Number(json, "layer", 0);
        if (mv->seconds <= 0 || mv->seconds > 600 || mv->layer < 0 || mv->layer >= ACT_LAYERS) {
            R36Log("skeleton: %s: move '%s' needs \"seconds\" and a \"layer\" from 0 to %d", m->path, mv->name, ACT_LAYERS - 1);
            return false;
        }
        mv->firstTrack = tracks;
        const cJSON *bone;
        cJSON_ArrayForEach(bone, cJSON_GetObjectItem(json, "bones")) {
            int b = BoneIndex(m, bones, bone->string);
            if (b < 0) {
                R36Log("skeleton: %s: move '%s' moves a bone that is not there: '%s'", m->path, mv->name, bone->string);
                continue;
            }
            const cJSON *channel;
            cJSON_ArrayForEach(channel, bone) {
                int c = 0;
                while (c < 5 && strcmp(CHANNELS[c], channel->string) != 0) c++;
                if (c == 5) {
                    R36Log("skeleton: %s: '%s' is not x, y, angle, sx or sy", m->path, channel->string);
                    continue;
                }
                m->tracks = Grow(m->tracks, tracks, &trackCap, sizeof *m->tracks);
                Track *tr = &m->tracks[tracks];
                *tr = (Track){b, c, 0, 0};
                if (!ReadKeys(m, channel, &keyCap, &keys, tr)) {
                    R36Log("skeleton: %s: move '%s': keys are [time, value] (times growing), or [time, value, \"step\"]", m->path, mv->name);
                    return false;
                }
                tracks++;
            }
        }
        mv->trackCount = tracks - mv->firstTrack;
        mv->firstOrder = orders;
        const cJSON *key;
        cJSON_ArrayForEach(key, cJSON_GetObjectItem(json, "order")) {
            const cJSON *t = cJSON_GetArrayItem(key, 0), *list = cJSON_GetArrayItem(key, 1), *p;
            bool ok = cJSON_IsNumber(t) && cJSON_GetArraySize(list) == m->pieceCount;
            m->orders = Grow(m->orders, orders, &orderCap, sizeof *m->orders);
            m->orders[orders] = (OrderKey){ok ? (float)t->valuedouble : 0, values};
            cJSON_ArrayForEach(p, list) {
                ok = ok && cJSON_IsNumber(p) && p->valueint >= 0 && p->valueint < m->pieceCount;
                m->orderValues = Grow(m->orderValues, values, &valueCap, sizeof *m->orderValues);
                m->orderValues[values++] = ok ? p->valueint : 0;
            }
            if (!ok || (orders > mv->firstOrder && m->orders[orders - 1].t > m->orders[orders].t)) {
                R36Log("skeleton: %s: move '%s': an order is [time, [every piece once, back to front]], times growing", m->path, mv->name);
                return false;
            }
            orders++;
        }
        mv->orderCount = orders - mv->firstOrder;
    }
    return true;
}

static bool ReadSkins(Rig *m, const cJSON *json) {
    const cJSON *image = cJSON_GetObjectItem(json, "image"), *skins = cJSON_GetObjectItem(json, "skins"), *s;
    int n = (cJSON_IsString(image) ? 1 : 0) + cJSON_GetArraySize(skins);
    m->skins = calloc((size_t)(n ? n : 1), sizeof *m->skins);
    if (cJSON_IsString(image)) m->skins[m->skinCount++] = (Look){Copy(""), Beside(m->path, image->valuestring)};
    cJSON_ArrayForEach(s, skins) {
        if (!cJSON_IsString(s)) continue;
        char *path = Beside(m->path, s->valuestring);
        if (m->skinCount == 1 && !m->skins[0].name[0] && strcmp(m->skins[0].path, path) == 0) {
            free(path);   // the image is this skin: it takes the skin's name
            free(m->skins[0].name);
            m->skins[0].name = Copy(s->string);
            continue;
        }
        m->skins[m->skinCount++] = (Look){Copy(s->string), path};
    }
    return m->skinCount ? true : Fail(m->path, "needs an \"image\" (or \"skins\")");
}

static int MoveIndex(const Rig *m, const char *name) {
    for (int i = 0; name && i < m->moveCount; i++)
        if (strcmp(m->moves[i].name, name) == 0) return i;
    return -1;
}

static void Measure(Rig *m) {   // its size standing: rest pose, no moves
    SkeletonActor *a = calloc(1, sizeof *a + sizeof(Vector2) * (size_t)m->vertexCount);
    Affine *world = malloc(sizeof *world * (size_t)m->boneCount);
    a->model = m;
    for (int l = 0; l < ACT_LAYERS; l++) a->common.layer[l] = (Acting){-1, -1, 0};
    Pose(a, world);
    SkinMesh(m, world, a->at);
    float x0 = 0, x1 = 0, y0 = 0, y1 = 0, far = 0;
    for (int i = 0; i < m->vertexCount; i++) {
        Vector2 p = a->at[i];
        x0 = fminf(x0, p.x), x1 = fmaxf(x1, p.x), y0 = fminf(y0, p.y), y1 = fmaxf(y1, p.y);
        far = fmaxf(far, sqrtf(p.x * p.x + p.y * p.y));
    }
    m->width = fmaxf(x1 - x0, 1);
    m->height = fmaxf(-y0, 1);
    m->reach = far * 2 + 8;   // (its moves may take it further than it stands)
    free(world);
    free(a);
}

static Rig *Read(const char *path) {
    char *text = R36InternalLoadText(path);
    cJSON *json = text ? cJSON_Parse(text) : NULL;
    free(text);
    const cJSON *type = cJSON_GetObjectItem(json, "type");
    if (!cJSON_IsString(type) || strcmp(type->valuestring, "r36-skeleton") != 0) {
        cJSON_Delete(json);
        return NULL;   // (a character, or no file: actor.c says so)
    }
    Rig *m = calloc(1, sizeof *m);
    m->path = Copy(path);
    const cJSON *bones = cJSON_GetObjectItem(json, "bones");
    bool ok = ReadBones(m, bones) && ReadMesh(m, cJSON_GetObjectItem(json, "mesh")) &&
              ReadMoves(m, cJSON_GetObjectItem(json, "clips"), bones) && ReadSkins(m, json);
    for (int l = 0; ok && l < ACT_LAYERS; l++) m->start[l] = -1;
    const cJSON *start = cJSON_GetObjectItem(json, "start"), *s;
    if (ok && cJSON_IsArray(start)) {
        cJSON_ArrayForEach(s, start) {
            int i = cJSON_IsString(s) ? MoveIndex(m, s->valuestring) : -1;
            if (i < 0) R36Log("skeleton: %s: it starts with a move it does not have", path);
            else m->start[m->moves[i].layer] = i;
        }
    } else if (ok) {   // "idle", or else its first move
        int i = MoveIndex(m, "idle");
        i = i >= 0 ? i : 0;
        m->start[m->moves[i].layer] = i;
    }
    cJSON_Delete(json);
    if (!ok) {
        Free(m);
        return NULL;
    }
    Measure(m);
    return m;
}

static const Rig *Get(const char *path) {
    for (int i = 0; i < modelCount; i++)
        if (strcmp(models[i]->path, path) == 0) return models[i];
    Rig *m = Read(path);
    if (m && modelCount < MAX_MODELS) models[modelCount++] = m;
    else if (m) R36Log("skeleton: more than %d kinds of skeleton", MAX_MODELS);
    return m;   // (past the limit it still works; read again each time)
}

// ------------------------------------------------------------------------------------------------------- drawing

static Shader seeThrough;   // leaves out the empty pixels, so that they do not hide what is behind them

static const int RestOrder = 0;   // (its address: the rest order is on the GPU)

static void CloseSkeletons(void) {   // the window is about to close
    for (int i = 0; i < modelCount; i++)
        if (models[i]->mesh.vaoId || models[i]->mesh.vboId) {
            UnloadMesh(models[i]->mesh);   // (frees its arrays too)
            models[i]->mesh = (Mesh){0};
            models[i]->meshOrder = NULL;
        }
    for (int i = 0; i < modelCount; i++)
        for (int k = 0; k < models[i]->skinCount; k++) {
            Look *s = &models[i]->skins[k];
            if (s->texture.id) UnloadTexture(s->texture);
            s->texture = (Texture2D){0};
        }
    if (seeThrough.id) UnloadShader(seeThrough);
    seeThrough = (Shader){0};
}

static Texture2D Picture(const Rig *m, int skin) {
    Look *s = &m->skins[skin];
    if (s->texture.id || s->failed || !IsWindowReady()) return s->texture;
    Image img = LoadImage(s->path);
    if (!img.data) {
        s->failed = true;
        R36Log("skeleton: %s: its picture %s is not there", m->path, s->path);
        return s->texture;
    }
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    ImageAlphaPremultiply(&img);   // (like everything the 2D layer draws)
    s->texture = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(s->texture, TEXTURE_FILTER_POINT);
    if (!seeThrough.id) {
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
    }
    R36InternalOnClose(CloseSkeletons);
    return s->texture;
}

// The kind's mesh on the GPU, made the first time one is drawn (false: it can't be; draw triangle by triangle).
static bool Upload(Rig *m, Texture2D tex) {
    if (m->mesh.vboId) return m->meshW == tex.width && m->meshH == tex.height;
    if (m->meshFailed || m->vertexCount > 65535) return false;
    Mesh mesh = {0};
    mesh.vertexCount = m->vertexCount;
    mesh.triangleCount = m->triangleCount;
    mesh.vertices = MemAlloc(sizeof(float) * 3 * (unsigned)m->vertexCount);
    mesh.texcoords = MemAlloc(sizeof(float) * 2 * (unsigned)m->vertexCount);
    mesh.indices = MemAlloc(sizeof(unsigned short) * 3 * (unsigned)m->triangleCount);
    for (int i = 0; i < m->vertexCount; i++) {
        mesh.texcoords[2 * i] = m->vertices[i].u / (float)tex.width;
        mesh.texcoords[2 * i + 1] = m->vertices[i].v / (float)tex.height;
    }
    for (int i = 0; i < 3 * m->triangleCount; i++) mesh.indices[i] = (unsigned short)m->triangles[i];
    UploadMesh(&mesh, true);
    if (!mesh.vboId || !mesh.vboId[0]) {
        m->meshFailed = true;
        UnloadMesh(mesh);
        return false;
    }
    m->mesh = mesh;
    m->material = LoadMaterialDefault();
    m->meshW = tex.width, m->meshH = tex.height;
    m->meshOrder = &RestOrder;
    R36InternalOnClose(CloseSkeletons);
    return true;
}

// Draws the corners in at[] (screen) with the pieces in this order: two uploads and one draw call.
static void DrawUploaded(Rig *m, const Vector2 *at, const int *order, Texture2D tex, float z, Color c) {
    float *v = m->mesh.vertices;
    for (int i = 0; i < m->vertexCount; i++) v[3 * i] = at[i].x, v[3 * i + 1] = at[i].y, v[3 * i + 2] = z;
    UpdateMeshBuffer(m->mesh, 0, v, (int)sizeof(float) * 3 * m->vertexCount, 0);
    const int *want = order ? order : &RestOrder;
    if (want != m->meshOrder) {   // another order (another move, or another creature of this kind): its triangles again
        int k = 0;
        for (int pi = 0; pi < m->pieceCount; pi++) {
            int piece = order ? order[pi] : pi, first = m->pieces[piece][0], count = m->pieces[piece][1];
            for (int i = 3 * first; i < 3 * (first + count); i++) m->mesh.indices[k++] = (unsigned short)m->triangles[i];
        }
        UpdateMeshBuffer(m->mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_INDICES, m->mesh.indices,
                         (int)sizeof(unsigned short) * 3 * m->triangleCount, 0);
        m->meshOrder = want;
    }
    rlDrawRenderBatchActive();   // what was drawn before it stays behind it
    m->material.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    m->material.maps[MATERIAL_MAP_DIFFUSE].color = c;
    rlDisableBackfaceCulling();   // turned or mirrored bones wind their triangles the other way
    DrawMesh(m->mesh, m->material, MatrixIdentity());
    rlEnableBackfaceCulling();
}

static void Draw(const SpriteImpl *s, float z, float room) {
    const R36Sprite *o = &s->pub;
    SkeletonActor *a = (SkeletonActor *)s->actor;
    const Rig *m = a->model;
    Vector2 off = W2ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float zoom = W.cam.zoom > 0 ? W.cam.zoom : 1, sx = fabsf(o->scaleX) * zoom, sy = fabsf(o->scaleY) * zoom;
    float x = o->x * zoom + off.x, y = o->y * zoom + off.y, reach = m->reach * fmaxf(sx, sy);
    if (x < -reach || y < -reach || x > ViewW() + reach || y > ViewH() + reach) return;
    Texture2D tex = Picture(m, a->skin);
    if (!tex.id) return;

    Affine world[MAX_BONES];
    Pose(a, world);
    SkinMesh(m, world, a->at);
    bool turned = o->flipX != (o->scaleX < 0), upsideDown = o->flipY != (o->scaleY < 0);
    float turn = o->angle * DEG2RAD, co = o->angle != 0 ? cosf(turn) : 1, si = o->angle != 0 ? sinf(turn) : 0;
    float dx = (0.5f - o->originX) * m->width, dy = (1 - o->originY) * m->height;
    for (int i = 0; i < m->vertexCount; i++) {   // to the screen
        float px = ((turned ? -a->at[i].x : a->at[i].x) + dx) * sx;
        float py = ((upsideDown ? -m->height - a->at[i].y : a->at[i].y) + dy) * sy;
        a->at[i] = (Vector2){x + px * co - py * si, y + px * si + py * co};
    }

    // Its pieces overlap: see-through, they would show through each other. So it is drawn front to back, each triangle a
    // little deeper than the one before, and every pixel keeps only the piece in front.
    bool ghost = o->alpha < 1 || o->tint.a < 255 || o->blend != R36_BLEND_NORMAL;
    if (ghost) {
        BeginShaderMode(seeThrough);
        rlDrawRenderBatchActive();
        rlEnableDepthMask();
    }
    Color c = Premul(o->tint, o->alpha);
    const int *order = Order(a);
    if (!ghost && Upload((Rig *)m, tex)) {
        DrawUploaded((Rig *)m, a->at, order, tex, z, c);
        W.drawnArea += m->width * m->height * sx * sy * 0.5f;   // (about: what it covers, for the statistics)
        return;
    }
    float iw = 1.0f / (float)tex.width, ih = 1.0f / (float)tex.height, step = room / (float)(m->triangleCount + 1);
    int k = 0;
    float area = 0;
    // One run of triangles for the whole creature (rlgl starts a new batch by itself when one fills up): per-triangle
    // begin/end and texture calls cost more than the drawing on the console.
    rlSetTexture(tex.id);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(c.r, c.g, c.b, c.a);
    rlNormal3f(0, 0, 1);
    for (int pi = 0; pi < m->pieceCount; pi++) {
        int piece = ghost ? m->pieceCount - 1 - pi : pi;
        piece = order ? order[piece] : piece;
        int first = m->pieces[piece][0], count = m->pieces[piece][1];
        for (int ti = 0; ti < count; ti++, k++) {
            const int *t = &m->triangles[3 * (first + (ghost ? count - 1 - ti : ti))];
            int i0 = t[0], i1 = t[1], i2 = t[2];
            Vector2 p0 = a->at[i0], p1 = a->at[i1], p2 = a->at[i2];
            float cross = (p1.x - p0.x) * (p2.y - p0.y) - (p1.y - p0.y) * (p2.x - p0.x);
            if (cross > 0) {   // the GPU skips triangles seen from behind: always the same way round
                int swap = i1;
                i1 = i2, i2 = swap;
            }
            float depth = ghost ? z - step * (float)k : z;
            const int corner[3] = {i0, i1, i2};
            for (int ci = 0; ci < 3; ci++) {
                const Vertex *v = &m->vertices[corner[ci]];
                rlTexCoord2f(v->u * iw, v->v * ih);
                rlVertex3f(a->at[corner[ci]].x, a->at[corner[ci]].y, depth);
            }
            area += fabsf(cross) / 2;
        }
    }
    rlEnd();
    W.drawnArea += area;
    if (ghost) {
        rlDrawRenderBatchActive();
        rlDisableDepthMask();
        EndShaderMode();
    }
}

// --------------------------------------------------------------------------------------------------------- actors

static int SkeletonFind(const ActorCommon *a, const char *name) { return MoveIndex(((const SkeletonActor *)a)->model, name); }

static ActClip SkeletonClip(const ActorCommon *a, int clip) {
    const Move *mv = &((const SkeletonActor *)a)->model->moves[clip];
    return (ActClip){mv->name, mv->seconds, mv->loop, mv->stays, mv->layer};
}

static const ActorKind SKELETON = {SkeletonFind, SkeletonClip};

static SkeletonActor *SkeletonOf(const R36Sprite *s) {
    const ActorCommon *a = s ? (const ActorCommon *)((const SpriteImpl *)s)->actor : NULL;
    return a && a->kind == &SKELETON ? (SkeletonActor *)a : NULL;
}

R36Sprite *R36InternalAddSkeleton(float x, float y, const char *path) {
    const Rig *m = Get(path);
    if (!m) return NULL;
    SpriteImpl *s = (SpriteImpl *)R36AddSprite(x, y, NULL);
    SkeletonActor *a = calloc(1, sizeof *a + sizeof(Vector2) * (size_t)m->vertexCount);   // (freed with the sprite)
    a->model = m;
    memcpy(a->common.start, m->start, sizeof a->common.start);
    R36InternalActorStart(s, &a->common, &SKELETON, (W2Actor){m->width, m->height, NULL, NULL, Draw});
    s->pub.originY = 1;
    s->pub.scaleX = s->pub.scaleY = R36InternalPixelArt() ? 1 : 3;
    return &s->pub;
}

void R36InternalSetSkeletonSkin(R36Sprite *s, const char *skin) {
    SkeletonActor *a = SkeletonOf(s);
    if (!a) return;
    for (int i = 0; skin && i < a->model->skinCount; i++)
        if (strcmp(a->model->skins[i].name, skin) == 0) {
            a->skin = i;
            return;
        }
    R36Log("skeleton: %s has no skin '%s'", a->model->path, skin ? skin : "(null)");
}

int R36InternalSkeletonPose(const R36Sprite *s, Vector2 *out, int max) {
    SkeletonActor *a = SkeletonOf(s);
    if (!a) return -1;
    Affine world[MAX_BONES];
    Pose(a, world);
    SkinMesh(a->model, world, a->at);
    int n = a->model->vertexCount < max ? a->model->vertexCount : max;
    memcpy(out, a->at, sizeof *out * (size_t)n);
    return a->model->vertexCount;
}

int R36InternalSkeletonOrder(const R36Sprite *s, int *out, int max) {
    SkeletonActor *a = SkeletonOf(s);
    if (!a) return -1;
    const int *order = Order(a);
    for (int i = 0; i < a->model->pieceCount && i < max; i++) out[i] = order ? order[i] : i;
    return a->model->pieceCount;
}

const char *R36InternalSkeletonImage(const R36Sprite *s) {
    SkeletonActor *a = SkeletonOf(s);
    return a ? a->model->skins[a->skin].path : NULL;
}
