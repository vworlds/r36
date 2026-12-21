// character.c - characters made of parts (r36_character.h): what they wear, their JSON files, and their pictures: which
// pieces of the atlas go where at any moment. actor.c puts them in the 2D layer.
// The parts, skeleton and animations are tables made by sdk/tools/make_characters.py. The editor is
// character_editor.c. Games that use none of this do not link it.
#include "r36_internal.h"
#include "character.h"
#include "cJSON.h"
#include "r36_character_png.h"
#include "rlgl.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "character_data.h"

static const Color SKIN = {255, 238, 197, 255}, HAIR = {120, 72, 44, 255}, EYES = {70, 44, 30, 255};

// The editor's colours.
const Color R36_CHAR_SKINS[R36_CHAR_COLORS] = {
    {255, 238, 197, 255}, {250, 218, 178, 255}, {232, 184, 138, 255}, {200, 146, 98, 255}, {152, 102, 68, 255},
    {108, 72, 52, 255},   {150, 204, 120, 255}, {132, 180, 232, 255}, {204, 160, 224, 255}, {190, 190, 200, 255}};
const Color R36_CHAR_HAIRS[R36_CHAR_COLORS] = {
    {120, 72, 44, 255}, {60, 46, 46, 255},   {238, 200, 96, 255},  {214, 98, 48, 255},   {190, 44, 48, 255},
    {240, 240, 245, 255}, {150, 150, 165, 255}, {92, 160, 240, 255}, {236, 120, 180, 255}, {104, 200, 120, 255}};
const Color R36_CHAR_EYES[R36_CHAR_COLORS] = {
    {70, 44, 30, 255}, {30, 30, 36, 255},   {52, 100, 200, 255}, {90, 180, 230, 255}, {48, 140, 76, 255},
    {150, 110, 40, 255}, {130, 70, 180, 255}, {200, 48, 48, 255}, {230, 110, 170, 255}, {130, 134, 150, 255}};

static const char *const SLOT_NAMES[R36_SLOT_COUNT] = {
    "eyes", "hair", "beard", "shirt", "pants", "armor", "helmet", "back", "hand", "other_hand", "mount"};

// ------------------------------------------------------------------------------------------------------- the parts

// Both hands take the same parts, listed once, under the hand.
static int PartSlot(R36CharacterSlot slot) { return slot == R36_SLOT_OTHER_HAND ? R36_SLOT_HAND : (int)slot; }

static int FindPart(const char *name) {
    for (int i = 0; name && i < CHAR_PARTS; i++)
        if (strcmp(PARTS[i].name, name) == 0) return i;
    return -1;
}

static int FirstPart(R36CharacterSlot slot) {
    int i = 0;
    while (i < CHAR_PARTS && PARTS[i].slot != PartSlot(slot)) i++;
    return i;
}

int R36PartCount(R36CharacterSlot slot) {
    int n = 0;
    for (int i = 0; i < CHAR_PARTS; i++) n += PARTS[i].slot == PartSlot(slot);
    return n;
}

const char *R36PartName(R36CharacterSlot slot, int index) {
    return index >= 0 && index < R36PartCount(slot) ? PARTS[FirstPart(slot) + index].name : NULL;
}

const char *R36SlotName(R36CharacterSlot slot) { return slot >= 0 && slot < R36_SLOT_COUNT ? SLOT_NAMES[slot] : NULL; }

bool R36EquipIn(R36Character *c, R36CharacterSlot slot, const char *part) {
    int i = FindPart(part);
    if (i < 0) {
        R36Log("character: there is no part '%s' (r36 docs characters lists them)", part ? part : "(null)");
        return false;
    }
    if (slot < 0 || slot >= R36_SLOT_COUNT || PARTS[i].slot != PartSlot(slot)) {
        R36Log("character: '%s' does not go in slot %s but in %s", part, R36SlotName(slot) ? R36SlotName(slot) : "?",
               SLOT_NAMES[PARTS[i].slot]);
        return false;
    }
    c->parts[slot] = (short)(i + 1);
    return true;
}

bool R36Equip(R36Character *c, const char *part) {
    int i = FindPart(part);
    return R36EquipIn(c, i < 0 ? 0 : PARTS[i].kind == KIND_SHIELD ? R36_SLOT_OTHER_HAND : (R36CharacterSlot)PARTS[i].slot, part);
}

void R36Unequip(R36Character *c, R36CharacterSlot slot) {
    if (slot >= 0 && slot < R36_SLOT_COUNT) c->parts[slot] = 0;
}

const char *R36Equipped(const R36Character *c, R36CharacterSlot slot) {
    int i = slot >= 0 && slot < R36_SLOT_COUNT ? c->parts[slot] : 0;
    return i > 0 && i <= CHAR_PARTS ? PARTS[i - 1].name : NULL;
}

R36Character R36NewCharacter(void) {
    R36Character c = {.name = "Hero", .skin = SKIN, .hair = HAIR, .eyes = EYES};
    R36Equip(&c, "eyes_1");
    R36Equip(&c, "hair_1");
    R36Equip(&c, "blue_coat");
    R36Equip(&c, "brown_pants");
    return c;
}

R36Character R36RandomCharacter(void) {
    // out of 10: how often a character has something there
    static const int CHANCE[R36_SLOT_COUNT] = {10, 10, 2, 10, 10, 4, 3, 4, 8, 4, 1};
    // people's skins (the first 6), not the editor's green and blue ones
    R36Character c = {.name = "Hero", .skin = R36_CHAR_SKINS[GetRandomValue(0, 5)],
                      .hair = R36_CHAR_HAIRS[GetRandomValue(0, R36_CHAR_COLORS - 1)],
                      .eyes = R36_CHAR_EYES[GetRandomValue(0, R36_CHAR_COLORS - 1)]};
    for (int s = 0; s < R36_SLOT_COUNT; s++) {
        if (GetRandomValue(1, 10) > CHANCE[s]) continue;
        const char *part = R36PartName(s, GetRandomValue(0, R36PartCount(s) - 1));
        R36EquipIn(&c, s, part);
    }
    return c;
}

// ------------------------------------------------------------------------------------------------------------ JSON

static void AddColor(cJSON *to, const char *name, Color c) {
    if (c.a) cJSON_AddStringToObject(to, name, TextFormat("#%02x%02x%02x", c.r, c.g, c.b));
}

static void ReadColor(const cJSON *from, const char *name, Color *c) {
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItem(from, name));
    unsigned r, g, b;
    if (s && strlen(s) == 7 && sscanf(s, "#%2x%2x%2x", &r, &g, &b) == 3)
        *c = (Color){(unsigned char)r, (unsigned char)g, (unsigned char)b, 255};
}

char *R36CharacterToJson(const R36Character *c) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "r36-character");
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON_AddStringToObject(root, "name", c->name);
    cJSON *colors = cJSON_AddObjectToObject(root, "colors");
    AddColor(colors, "skin", c->skin);
    AddColor(colors, "hair", c->hair);
    AddColor(colors, "eyes", c->eyes);
    cJSON *parts = cJSON_AddObjectToObject(root, "parts");
    for (int s = 0; s < R36_SLOT_COUNT; s++)
        if (R36Equipped(c, s)) cJSON_AddStringToObject(parts, SLOT_NAMES[s], R36Equipped(c, s));
    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    return text;
}

bool R36CharacterFromJson(R36Character *c, const char *json) {
    cJSON *root = json ? cJSON_Parse(json) : NULL;
    const char *type = cJSON_GetStringValue(cJSON_GetObjectItem(root, "type"));
    bool ok = type && strcmp(type, "r36-character") == 0;
    if (ok) {
        R36Character out = {0};
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(root, "name"));
        snprintf(out.name, sizeof out.name, "%s", name ? name : "");
        const cJSON *colors = cJSON_GetObjectItem(root, "colors"), *parts = cJSON_GetObjectItem(root, "parts");
        ReadColor(colors, "skin", &out.skin);
        ReadColor(colors, "hair", &out.hair);
        ReadColor(colors, "eyes", &out.eyes);
        for (int s = 0; s < R36_SLOT_COUNT; s++) {   // a part this version does not know is left out (and logged)
            const char *part = cJSON_GetStringValue(cJSON_GetObjectItem(parts, SLOT_NAMES[s]));
            if (part) R36EquipIn(&out, s, part);
        }
        *c = out;
    }
    cJSON_Delete(root);
    return ok;
}

bool R36LoadCharacter(R36Character *c, const char *path) {
    char *text = R36InternalLoadText(path);
    bool ok = text && R36CharacterFromJson(c, text);
    if (!ok) R36Log("character: %s %s", path ? path : "(null)", text ? "is not a character file" : "is not there");
    free(text);
    return ok;
}

bool R36SaveCharacter(const R36Character *c, const char *path) {
    char *text = R36CharacterToJson(c);
    bool ok = text && R36InternalSaveText(path, text);
    free(text);
    return ok;
}

// ------------------------------------------------------------------------------------------------------- the pose
// Where every node of the skeleton is at a moment of an animation: x' = a*x + c*y + x0, y' = b*x + d*y + y0, in art
// pixels from the feet (y down).

typedef struct Joint { float a, b, c, d, x, y; } Joint;

int R36InternalClip(const char *name) {
    for (int i = 0; name && i < CHAR_CLIPS; i++)
        if (strcmp(CLIPS[i].name, name) == 0) return i;
    return -1;
}

const char *R36InternalClipName(int clip) { return CLIPS[clip].name; }
float R36InternalClipSeconds(int clip) { return CLIPS[clip].seconds; }
bool R36InternalClipLoops(int clip) { return CLIPS[clip].loop; }

int R36InternalClipFor(const R36Character *c, int clip) {
    int weapon = c->parts[R36_SLOT_HAND] - 1, kind = weapon >= 0 && weapon < CHAR_PARTS ? PARTS[weapon].kind : KIND_PLAIN;
    if (kind != KIND_BOW && kind != KIND_MAGIC) return clip;
    if (strcmp(CLIPS[clip].name, "attack") == 0) return R36InternalClip(kind == KIND_BOW ? "attack_bow" : "attack_magic");
    if (strcmp(CLIPS[clip].name, "skill") == 0) return R36InternalClip(kind == KIND_BOW ? "skill_bow" : "skill_magic");
    return clip;
}

float R36CharacterAnimSeconds(const char *animation) {
    int i = R36InternalClip(animation);
    return i < 0 ? 0 : CLIPS[i].seconds;
}

static void Pose(int clip, float time, bool mounted, Joint out[CHAR_NODES]) {
    float v[CHAR_NODES][5];
    for (int n = 0; n < CHAR_NODES; n++) {
        v[n][0] = NODES[n].x;
        v[n][1] = NODES[n].y;
        v[n][2] = NODES[n].angle;
        v[n][3] = v[n][4] = 1;
    }
    float seconds = CLIPS[clip].seconds, u = time > 0 ? time / seconds : 0;
    if (CLIPS[clip].loop) u -= floorf(u);
    u = fminf(u, 1) * CLIPS[clip].steps;
    int step = u >= CLIPS[clip].steps ? CLIPS[clip].steps - 1 : (int)u;
    for (int t = CLIPS[clip].firstTrack; t < CLIPS[clip].firstTrack + CLIPS[clip].tracks; t++) {
        if (mounted && TRACKS[t].node == CHAR_ROOT_NODE && TRACKS[t].channel == 1) continue;   // riders do not jump off
        const float *at = VALUES + TRACKS[t].first + step;
        v[TRACKS[t].node][TRACKS[t].channel] = at[0] + (at[1] - at[0]) * (u - step);
    }
    v[0][1] = mounted ? v[0][1] - CHAR_SEAT : 0;   // node 0: the rider
    for (int n = 0; n < (mounted ? CHAR_NODES : CHAR_MOUNT_NODE); n++) {   // (the mount's nodes are the last ones)
        float turn = v[n][2] * DEG2RAD, s = turn != 0 ? sinf(turn) : 0, c = turn != 0 ? cosf(turn) : 1;
        Joint m = {c * v[n][3], s * v[n][3], -s * v[n][4], c * v[n][4], v[n][0], v[n][1]};
        if (NODES[n].parent >= 0) {
            Joint p = out[NODES[n].parent];
            m = (Joint){p.a * m.a + p.c * m.b, p.b * m.a + p.d * m.b, p.a * m.c + p.c * m.d, p.b * m.c + p.d * m.d,
                            p.a * m.x + p.c * m.y + p.x, p.b * m.x + p.d * m.y + p.y};
        }
        out[n] = m;
    }
}

// ----------------------------------------------------------------------------------- what to draw, back to front

#define HAIR_CUT 3   // under a helmet, hair shows from this far below the middle of the head

// Seen from its other side (turned), what one hand has in front of the body the other one has behind it.
static int Order(int spot, bool turned) {
    static const unsigned char SWAP[][2] = {{SPOT_FAR_ARM, SPOT_NEAR_ARM}, {SPOT_FAR_SLEEVE, SPOT_NEAR_SLEEVE},
        {SPOT_FAR_SHOULDER, SPOT_NEAR_SHOULDER}, {SPOT_HAND, SPOT_OTHER_HAND}, {SPOT_HAND_SHIELD, SPOT_OTHER_HAND_SHIELD}};
    for (size_t i = 0; turned && i < sizeof SWAP / sizeof SWAP[0]; i++)
        for (int k = 0; k < 2; k++)
            if (spot == SWAP[i][k]) return SPOTS[SWAP[i][1 - k]].order;
    return SPOTS[spot].order;
}

int R36InternalCharacterItems(const R36Character *c, bool turned, CharItem *items) {
    int n = 0;
    // The animations aim a bow with the arm in front: with a bow, the two hands change places.
    int weapon = c->parts[R36_SLOT_HAND] - 1;
    bool bow = weapon >= 0 && weapon < CHAR_PARTS && PARTS[weapon].kind == KIND_BOW;
    if (bow) turned = false;   // archers always hold it in front
    bool helmet = c->parts[R36_SLOT_HELMET] > 0;
    for (int s = -1; s < R36_SLOT_COUNT; s++) {
        int part = s < 0 ? CHAR_PARTS : c->parts[s] - 1;   // -1: the body
        if (part < 0 || part > CHAR_PARTS) continue;
        for (int p = PARTS[part].first; p < PARTS[part].first + PARTS[part].count && n < CHAR_MAX_ITEMS; p++) {
            int spot = PIECES[p].spot;
            if (s == (bow ? R36_SLOT_HAND : R36_SLOT_OTHER_HAND)) spot = spot == SPOT_HAND_SHIELD ? SPOT_OTHER_HAND_SHIELD : SPOT_OTHER_HAND;
            int cut = 0, order = Order(spot, turned);
            if (s == R36_SLOT_HAIR && helmet) {   // only what is long enough to come out under it
                cut = (int)fmaxf(0, ceilf(PIECES[p].py + HAIR_CUT));
                if (cut >= PIECES[p].h) continue;
                order = SPOTS[SPOT_HEAD].order - 1;   // behind the face: no fringe over it
            }
            int i = n++;
            for (; i > 0 && items[i - 1].order > order; i--) items[i] = items[i - 1];
            items[i] = (CharItem){(short)p, (short)order, (unsigned char)spot, (unsigned char)cut};
        }
    }
    return n;
}

static Color Tint(const R36Character *c, int spot) {
    Color t = WHITE;
    switch (SPOTS[spot].tint) {
        case TINT_SKIN: t = c->skin.a ? c->skin : SKIN; break;
        case TINT_HAIR: t = c->hair.a ? c->hair : HAIR; break;
        case TINT_EYES: t = c->eyes.a ? c->eyes : EYES; break;
    }
    t.a = 255;
    return t;
}

void R36InternalCharacterQuads(const R36Character *c, const CharItem *items, int n, int clip, float time, bool turned, CharQuad *out) {
    Joint pose[CHAR_NODES];
    Pose(clip, time, c->parts[R36_SLOT_MOUNT] > 0, pose);
    for (int i = 0; i < n; i++) {
        int p = items[i].piece, cut = items[i].cut;
        Joint m = pose[SPOTS[items[i].spot].node];
        float x0 = -PIECES[p].px, y0 = cut - PIECES[p].py, x1 = x0 + PIECES[p].w, y1 = y0 + PIECES[p].h - cut;
        float u0 = PIECES[p].x, v0 = (float)(PIECES[p].y + cut), u1 = u0 + PIECES[p].w, v1 = (float)(PIECES[p].y + PIECES[p].h);
        const Vector2 at[4] = {{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}}, uv[4] = {{u0, v0}, {u0, v1}, {u1, v1}, {u1, v0}};
        for (int k = 0; k < 4; k++) {
            int from = turned ? 3 - k : k;   // mirrored, the corners go the other way round
            float x = m.a * at[from].x + m.c * at[from].y + m.x, y = m.b * at[from].x + m.d * at[from].y + m.y;
            out[i].p[k] = (Vector2){turned ? -x : x, y};
            out[i].uv[k] = uv[from];
        }
        out[i].tint = Tint(c, items[i].spot);
    }
}

// -------------------------------------------------------------------------------------------- drawn by the GPU

Image R36InternalCharacterAtlas(void) {
    Image img = LoadImageFromMemory(".png", R36_CHARACTER_PNG, (int)sizeof R36_CHARACTER_PNG);
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    return img;
}

static Texture2D atlasTexture;

void R36InternalCharacterClose(void) {   // the window is about to close
    if (atlasTexture.id) UnloadTexture(atlasTexture);
    atlasTexture = (Texture2D){0};
}

static bool AtlasTexture(void) {
    if (atlasTexture.id) return true;
    if (!IsWindowReady()) return false;
    Image img = R36InternalCharacterAtlas();
    atlasTexture = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(atlasTexture, TEXTURE_FILTER_POINT);
    R36InternalOnClose(R36InternalCharacterClose);
    return atlasTexture.id != 0;
}

void R36DrawCharacter(const R36Character *c, const char *animation, float time, float x, float y, float scale, bool flipX) {
    if (!AtlasTexture()) return;
    CharItem items[CHAR_MAX_ITEMS];
    CharQuad quads[CHAR_MAX_ITEMS];
    int clip = R36InternalClip(animation), n = R36InternalCharacterItems(c, flipX, items);
    R36InternalCharacterQuads(c, items, n, R36InternalClipFor(c, clip < 0 ? 0 : clip), time, flipX, quads);
    rlSetTexture(atlasTexture.id);
    rlBegin(RL_QUADS);
    rlNormal3f(0, 0, 1);
    for (int i = 0; i < n; i++) {
        const CharQuad *q = &quads[i];
        rlColor4ub(q->tint.r, q->tint.g, q->tint.b, q->tint.a);
        for (int k = 0; k < 4; k++) {
            rlTexCoord2f(q->uv[k].x / (float)atlasTexture.width, q->uv[k].y / (float)atlasTexture.height);
            rlVertex2f(x + q->p[k].x * scale, y + q->p[k].y * scale);
        }
    }
    rlEnd();
    rlSetTexture(0);
}

// A part as it is worn, turned as in its picture: the pieces around the joints of a standing person.
static Rectangle PartBounds(int part, const Joint *pose, Vector2 *at) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int k = 0; k < PARTS[part].count; k++) {
        int p = PARTS[part].first + k;
        const Joint *m = &pose[SPOTS[PIECES[p].spot].node];
        at[k] = (Vector2){m->x - PIECES[p].px, m->y - PIECES[p].py};
        x0 = fminf(x0, at[k].x), y0 = fminf(y0, at[k].y);
        x1 = fmaxf(x1, at[k].x + PIECES[p].w), y1 = fmaxf(y1, at[k].y + PIECES[p].h);
    }
    return (Rectangle){x0, y0, x1 - x0, y1 - y0};
}

void R36InternalDrawPart(int part, float x, float y, float scale, float maxSize, const R36Character *c, Color tint) {
    if (part < 0 || part >= CHAR_PARTS || !AtlasTexture()) return;
    Joint pose[CHAR_NODES];
    Vector2 at[24];
    Pose(0, 0, false, pose);
    Rectangle r = PartBounds(part, pose, at);
    if (maxSize > 0) scale = fminf(scale, maxSize / fmaxf(r.width, r.height));
    for (int order = 0, last = -100000; order < PARTS[part].count; order++) {   // back to front (a horse has 14 pieces)
        int next = -1;
        for (int k = 0; k < PARTS[part].count; k++) {
            int o = SPOTS[PIECES[PARTS[part].first + k].spot].order * 32 + k;
            if (o > last && (next < 0 || o < SPOTS[PIECES[PARTS[part].first + next].spot].order * 32 + next)) next = k;
        }
        int p = PARTS[part].first + next;
        last = SPOTS[PIECES[p].spot].order * 32 + next;
        DrawTexturePro(atlasTexture, (Rectangle){PIECES[p].x, PIECES[p].y, PIECES[p].w, PIECES[p].h},
                       (Rectangle){x + (at[next].x - r.x - r.width / 2) * scale, y + (at[next].y - r.y - r.height / 2) * scale,
                                   PIECES[p].w * scale, PIECES[p].h * scale},
                       (Vector2){0, 0}, 0, c ? ColorTint(tint, Tint(c, PIECES[p].spot)) : tint);
    }
}

void R36DrawPart(const char *part, float x, float y, float scale, Color tint) {
    int i = FindPart(part);
    if (i >= 0) R36InternalDrawPart(i, x, y, scale, 0, NULL, tint);
}

int R36InternalPartIndex(R36CharacterSlot slot, int index) { return FirstPart(slot) + index; }
