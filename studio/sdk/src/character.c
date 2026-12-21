// character.c - characters made of parts (r36_character.h): what they wear, their JSON files, and their pictures:
// drawn directly with the GPU or, for the 2D layer's sprites, painted into a sheet by the CPU (no window needed).
// The parts, skeleton and animations are tables made by sdk/tools/make_characters.py. The editor is
// character_editor.c. Games that use none of this do not link it.
#include "r36_internal.h"
#include "character.h"
#include "cJSON.h"
#include "r36_character_png.h"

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

static int FindClip(const char *name) {
    for (int i = 0; name && i < CHAR_CLIPS; i++)
        if (strcmp(CLIPS[i].name, name) == 0) return i;
    return -1;
}

float R36CharacterAnimSeconds(const char *animation) {
    int i = FindClip(animation);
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
    for (int n = 0; n < CHAR_NODES; n++) {
        float s = sinf(v[n][2] * DEG2RAD), c = cosf(v[n][2] * DEG2RAD);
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

typedef struct Item { short piece, order; unsigned char spot, cut; } Item;   // cut: rows left out at the top
#define MAX_ITEMS 64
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

static int Items(const R36Character *c, bool turned, Item *items) {
    int n = 0;
    // The animations aim a bow with the arm in front: with a bow, the two hands change places.
    int weapon = c->parts[R36_SLOT_HAND] - 1;
    bool bow = weapon >= 0 && weapon < CHAR_PARTS && PARTS[weapon].kind == KIND_BOW;
    if (bow) turned = false;   // archers always hold it in front
    bool helmet = c->parts[R36_SLOT_HELMET] > 0;
    for (int s = -1; s < R36_SLOT_COUNT; s++) {
        int part = s < 0 ? CHAR_PARTS : c->parts[s] - 1;   // -1: the body
        if (part < 0 || part > CHAR_PARTS) continue;
        for (int p = PARTS[part].first; p < PARTS[part].first + PARTS[part].count && n < MAX_ITEMS; p++) {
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
            items[i] = (Item){(short)p, (short)order, (unsigned char)spot, (unsigned char)cut};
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

// -------------------------------------------------------------------------------------------- drawn by the GPU

static Texture2D atlasTexture;

void R36InternalCharacterClose(void) {   // the window is about to close
    if (atlasTexture.id) UnloadTexture(atlasTexture);
    atlasTexture = (Texture2D){0};
}

static bool AtlasTexture(void) {
    if (atlasTexture.id) return true;
    if (!IsWindowReady()) return false;
    Image img = LoadImageFromMemory(".png", R36_CHARACTER_PNG, (int)sizeof R36_CHARACTER_PNG);
    atlasTexture = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(atlasTexture, TEXTURE_FILTER_POINT);
    R36InternalOnClose(R36InternalCharacterClose);
    return atlasTexture.id != 0;
}

void R36DrawCharacter(const R36Character *c, const char *animation, float time, float x, float y, float scale, bool flipX) {
    int clip = FindClip(animation);
    if (!AtlasTexture()) return;
    Joint pose[CHAR_NODES];
    Item items[MAX_ITEMS];
    Pose(clip < 0 ? 0 : clip, time, c->parts[R36_SLOT_MOUNT] > 0, pose);
    int n = Items(c, flipX, items);
    for (int i = 0; i < n; i++) {
        int p = items[i].piece, cut = items[i].cut;
        Joint m = pose[SPOTS[items[i].spot].node];
        // only the last node of a chain is ever scaled, so this is a turn and a scale along the piece's own axes
        float w = PIECES[p].w * hypotf(m.a, m.b) * scale, h = (PIECES[p].h - cut) * hypotf(m.c, m.d) * scale;
        float px = PIECES[p].px / PIECES[p].w * w, py = (PIECES[p].py - cut) * hypotf(m.c, m.d) * scale, angle = atan2f(m.b, m.a) * RAD2DEG;
        Rectangle from = {PIECES[p].x, PIECES[p].y + cut, flipX ? -PIECES[p].w : PIECES[p].w, PIECES[p].h - cut};
        DrawTexturePro(atlasTexture, from, (Rectangle){x + (flipX ? -m.x : m.x) * scale, y + m.y * scale, w, h},
                       (Vector2){flipX ? w - px : px, py}, flipX ? -angle : angle, Tint(c, items[i].spot));
    }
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

// ---------------------------------------------------------------------------------- sheets, painted by the CPU

#define SHEET_FPS 15
#define SHEET_WIDTH 2048   // at most, in pixels

static Color *atlasPixels;   // kept: a game makes sheets again and again
static int atlasWidth;

static bool AtlasPixels(void) {
    if (atlasPixels) return true;
    Image img = LoadImageFromMemory(".png", R36_CHARACTER_PNG, (int)sizeof R36_CHARACTER_PNG);
    if (!img.data) return false;
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    atlasPixels = img.data;
    atlasWidth = img.width;
    return true;
}

// Premultiplied, as the 2D layer wants its textures: converting a whole sheet afterwards took longer than painting it.
static Color Over(Color s, Color to) {
    int rest = 255 - s.a;
    return (Color){(unsigned char)((s.r * s.a + to.r * rest) / 255), (unsigned char)((s.g * s.a + to.g * rest) / 255),
                   (unsigned char)((s.b * s.a + to.b * rest) / 255), (unsigned char)(s.a + to.a * rest / 255)};
}

// Paints one frame into the cell whose top left is `cell`. Returns the bounds of the painted pixels' area in art pixels
// from the feet (also what falls outside the cell), for the tests.
static Rectangle Paint(const R36Character *c, const Item *items, int n, int clip, float time, int scale, Color *cell, int stride) {
    Joint pose[CHAR_NODES];
    Pose(clip, time, c->parts[R36_SLOT_MOUNT] > 0, pose);
    int cw = CHAR_CELL_W * scale, ch = CHAR_CELL_H * scale;
    float bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    for (int i = 0; i < n; i++) {
        int p = items[i].piece, w = PIECES[p].w, h = PIECES[p].h;
        Joint m = pose[SPOTS[items[i].spot].node];
        // the corners, to find the area to fill
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int k = 0; k < 4; k++) {
            float lx = (k & 1 ? w : 0) - PIECES[p].px, ly = (k & 2 ? h : 0) - PIECES[p].py;
            float x = m.a * lx + m.c * ly + m.x, y = m.b * lx + m.d * ly + m.y;
            x0 = fminf(x0, x), x1 = fmaxf(x1, x), y0 = fminf(y0, y), y1 = fmaxf(y1, y);
        }
        bx0 = fminf(bx0, x0), bx1 = fmaxf(bx1, x1), by0 = fminf(by0, y0), by1 = fmaxf(by1, y1);
        float det = m.a * m.d - m.b * m.c;
        if (!cell || fabsf(det) < 1e-4f) continue;
        int left = (int)fmaxf(0, floorf((x0 + CHAR_CELL_W / 2.0f) * scale)), right = (int)fminf(cw, ceilf((x1 + CHAR_CELL_W / 2.0f) * scale));
        int top = (int)fmaxf(0, floorf((y0 + CHAR_FEET) * scale)), bottom = (int)fminf(ch, ceilf((y1 + CHAR_FEET) * scale));
        // from a pixel of the cell back to the picture, in 16.16 steps along a row
        float ia = m.d / det, ib = -m.b / det, ic = -m.c / det, id = m.a / det;
        int stepX = (int)(ia / scale * 65536), stepY = (int)(ib / scale * 65536);
        Color tint = Tint(c, items[i].spot);
        bool plain = SPOTS[items[i].spot].tint == TINT_NONE;
        const Color *from = atlasPixels + PIECES[p].y * atlasWidth + PIECES[p].x;
        for (int y = top; y < bottom; y++) {
            float dx = (left + 0.5f) / scale - CHAR_CELL_W / 2.0f - m.x, dy = (y + 0.5f) / scale - CHAR_FEET - m.y;
            int u = (int)floorf((ia * dx + ic * dy + PIECES[p].px) * 65536), v = (int)floorf((ib * dx + id * dy + PIECES[p].py) * 65536);
            Color *to = cell + y * stride + left;
            for (int x = left; x < right; x++, u += stepX, v += stepY, to++) {
                if (u < 0 || v < items[i].cut << 16 || u >= w << 16 || v >= h << 16) continue;
                Color s = from[(v >> 16) * atlasWidth + (u >> 16)];
                if (s.a == 0) continue;
                if (!plain) {
                    s.r = (unsigned char)(s.r * tint.r / 255);
                    s.g = (unsigned char)(s.g * tint.g / 255);
                    s.b = (unsigned char)(s.b * tint.b / 255);
                }
                *to = s.a == 255 ? s : Over(s, *to);
            }
        }
    }
    return (Rectangle){bx0, by0, bx1 - bx0, by1 - by0};
}

Rectangle R36InternalCharacterBounds(const R36Character *c, const char *animation, float time) {
    Item items[MAX_ITEMS];
    int n = Items(c, false, items);
    return Paint(c, items, n, FindClip(animation), time, 1, NULL, 0);
}

static bool Wanted(const char *list, const char *name) {   // is `name` a word of the list?
    size_t len = strlen(name);
    for (const char *p = list; p && *p;) {
        size_t word = strcspn(p, " ,");
        if (word == len && strncmp(p, name, len) == 0) return true;
        p += word;
        p += strspn(p, " ,");
    }
    return !list;
}

static int ClipFrames(int clip) { return (int)lroundf(CLIPS[clip].seconds * SHEET_FPS) + !CLIPS[clip].loop; }

Image R36InternalCharacterImage(const R36Character *c, int scale, const char *animations, int *firstFrames) {
    int frames = 0;
    for (int a = 0; a < CHAR_CLIPS; a++) {
        firstFrames[a] = Wanted(animations, CLIPS[a].name) ? frames : -1;
        if (firstFrames[a] >= 0) frames += ClipFrames(a);
    }
    if (frames == 0 || !AtlasPixels()) return (Image){0};
    int cw = CHAR_CELL_W * scale, ch = CHAR_CELL_H * scale, columns = SHEET_WIDTH / cw;
    if (columns > frames) columns = frames;
    int rows = (frames + columns - 1) / columns, stride = columns * cw;
    Color *pixels = calloc((size_t)stride * (size_t)(rows * ch), sizeof(Color));   // (the 2D layer frees it, as raylib does)
    if (!pixels) return (Image){0};
    Item items[MAX_ITEMS];
    int n = Items(c, false, items);
    for (int a = 0; a < CHAR_CLIPS; a++) {
        for (int f = 0; firstFrames[a] >= 0 && f < ClipFrames(a); f++) {
            int cell = firstFrames[a] + f;
            // a loop's last frame leads to its first; an animation that plays once ends on its last pose
            float time = CLIPS[a].seconds * f / (float)(CLIPS[a].loop ? ClipFrames(a) : ClipFrames(a) - 1);
            Paint(c, items, n, a, time, scale, pixels + (cell / columns) * ch * stride + (cell % columns) * cw, stride);
        }
    }
    return (Image){pixels, stride, rows * ch, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
}

int R36InternalCharacterAnims(const char ***names) {
    static const char *all[CHAR_CLIPS];
    for (int i = 0; i < CHAR_CLIPS; i++) all[i] = CLIPS[i].name;
    *names = all;
    return CHAR_CLIPS;
}

bool R36CharacterSheet(const R36Character *c, const char *key, int scale, const char *animations) {
    int first[CHAR_CLIPS];
    scale = scale < 1 ? 1 : scale > 8 ? 8 : scale;
    Image img = R36InternalCharacterImage(c, scale, animations, first);
    if (!img.data || !key) {
        R36Log("character: no sheet '%s': %s", key ? key : "(null)", animations ? animations : "out of memory");
        return false;
    }
    R36InternalAddSheet(key, img, CHAR_CELL_W * scale, CHAR_CELL_H * scale);
    for (int a = 0; a < CHAR_CLIPS; a++) {
        char name[128];
        snprintf(name, sizeof name, "%s.%s", key, CLIPS[a].name);
        float fps = CLIPS[a].loop ? ClipFrames(a) / CLIPS[a].seconds : (ClipFrames(a) - 1) / CLIPS[a].seconds;
        if (first[a] >= 0) R36AddAnim(name, key, first[a], first[a] + ClipFrames(a) - 1, fps, CLIPS[a].loop ? R36_LOOP : 0);
    }
    return true;
}

R36Sprite *R36AddCharacter(float x, float y, const char *key) {
    R36Sprite *s = R36AddSprite(x, y, key);
    s->originY = (float)CHAR_FEET / CHAR_CELL_H;
    char name[128];
    snprintf(name, sizeof name, "%s.idle", key);
    if (R36InternalHasAnim(name)) R36Play(s, name);
    return s;
}

void R36CharacterBody(R36Sprite *s) {
    float k = R36Height(s) / CHAR_CELL_H, w = 12 * k, h = 28 * k;
    R36EnableBody(s);
    R36SetBodySize(s, w, h, R36Width(s) / 2 - w / 2, CHAR_FEET * k - h);
}
