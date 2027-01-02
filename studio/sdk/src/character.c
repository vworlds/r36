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

typedef struct Piece { short x, y; unsigned char w, h; float px, py; unsigned char spot; } Piece;
typedef struct Part { const char *name; unsigned char slot, kind; short first, count; const char *labels; } Part;   // labels: "weapon bow"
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
    "eyes", "hair", "beard", "shirt", "pants", "armor", "helmet", "back", "hand", "other_hand", "mount", "body"};

// ------------------------------------------------------------------------------------------------------- the parts

// A part's number: the studio's first (then the body, that nobody chooses), and after them the game's own (R36LoadParts).
// Numbers do not change while the game runs; files have the names.
#define OWN_FIRST (CHAR_PARTS + 1)
static Part *own;
static Piece *ownPieces;
static int ownCount, ownPieceCount;
static Image ownArt;          // their pictures, under the studio's in the atlas
static int atlasVersion = 1;  // grows when the atlas does

static int PartEnd(void) { return OWN_FIRST + ownCount; }
static bool IsPart(int i) { return i >= 0 && i < PartEnd() && i != CHAR_PARTS; }
static const Part *PartAt(int i) { return i < OWN_FIRST ? &PARTS[i] : &own[i - OWN_FIRST]; }
static const Piece *PieceAt(int i) { return i < CHAR_PIECES ? &PIECES[i] : &ownPieces[i - CHAR_PIECES]; }

// Both hands take the same parts, listed once, under the hand.
static int PartSlot(R36CharacterSlot slot) { return slot == R36_SLOT_OTHER_HAND ? R36_SLOT_HAND : (int)slot; }

static int FindPart(const char *name) {
    for (int i = 0; name && i < PartEnd(); i++)
        if (IsPart(i) && strcmp(PartAt(i)->name, name) == 0) return i;
    return -1;
}

static int NthPart(R36CharacterSlot slot, int index) {   // -1: there are not so many
    for (int i = 0; index >= 0 && i < PartEnd(); i++)
        if (IsPart(i) && PartAt(i)->slot == PartSlot(slot) && index-- == 0) return i;
    return -1;
}

static int CountParts(R36CharacterSlot slot, int end) {
    int n = 0;
    for (int i = 0; i < end; i++) n += IsPart(i) && PartAt(i)->slot == PartSlot(slot);
    return n;
}

int R36PartCount(R36CharacterSlot slot) { return CountParts(slot, PartEnd()); }

const char *R36PartName(R36CharacterSlot slot, int index) {
    int i = NthPart(slot, index);
    return i >= 0 ? PartAt(i)->name : NULL;
}

const char *R36SlotName(R36CharacterSlot slot) { return slot >= 0 && slot < R36_SLOT_COUNT ? SLOT_NAMES[slot] : NULL; }

// Is the word one of the list's ("weapon bow": spaces between)?
bool R36InternalHasWord(const char *list, const char *word) {
    size_t n = word ? strlen(word) : 0;
    for (const char *p = list; n > 0 && p && *p;) {
        p += strspn(p, " ,");
        size_t len = strcspn(p, " ,");
        if (len == n && strncmp(p, word, n) == 0) return true;
        p += len;
    }
    return false;
}

const char *R36PartLabels(const char *part) {
    int i = FindPart(part);
    return i >= 0 && PartAt(i)->labels ? PartAt(i)->labels : "";
}

bool R36PartHasLabel(const char *part, const char *label) {
    int i = FindPart(part);
    return i >= 0 && label && (strcmp(SLOT_NAMES[PartAt(i)->slot], label) == 0 || R36InternalHasWord(PartAt(i)->labels, label));
}

bool R36EquipIn(R36Character *c, R36CharacterSlot slot, const char *part) {
    int i = FindPart(part);
    if (i < 0) {
        R36Log("character: there is no part '%s' (r36 docs characters lists them; the game's own need R36LoadParts first)", part ? part : "(null)");
        return false;
    }
    if (slot < 0 || slot >= R36_SLOT_COUNT || PartAt(i)->slot != PartSlot(slot)) {
        R36Log("character: '%s' does not go in slot %s but in %s", part, R36SlotName(slot) ? R36SlotName(slot) : "?",
               SLOT_NAMES[PartAt(i)->slot]);
        return false;
    }
    c->parts[slot] = (short)(i + 1);
    return true;
}

bool R36Equip(R36Character *c, const char *part) {
    int i = FindPart(part);
    return R36EquipIn(c, i < 0 ? 0 : PartAt(i)->kind == KIND_SHIELD ? R36_SLOT_OTHER_HAND : (R36CharacterSlot)PartAt(i)->slot, part);
}

void R36Unequip(R36Character *c, R36CharacterSlot slot) {
    if (slot >= 0 && slot < R36_SLOT_COUNT) c->parts[slot] = 0;
}

const char *R36Equipped(const R36Character *c, R36CharacterSlot slot) {
    int i = slot >= 0 && slot < R36_SLOT_COUNT ? c->parts[slot] : 0;
    return IsPart(i - 1) ? PartAt(i - 1)->name : NULL;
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
    static const int CHANCE[R36_SLOT_COUNT] = {10, 10, 2, 10, 10, 4, 3, 4, 8, 4, 1, 0};
    // people's skins (the first 6), not the editor's green and blue ones
    R36Character c = {.name = "Hero", .skin = R36_CHAR_SKINS[GetRandomValue(0, 5)],
                      .hair = R36_CHAR_HAIRS[GetRandomValue(0, R36_CHAR_COLORS - 1)],
                      .eyes = R36_CHAR_EYES[GetRandomValue(0, R36_CHAR_COLORS - 1)]};
    for (int s = 0; s < R36_SLOT_COUNT; s++) {
        if (GetRandomValue(1, 10) > CHANCE[s]) continue;
        const char *part = R36PartName(s, GetRandomValue(0, CountParts(s, CHAR_PARTS) - 1));   // (not the game's own)
        R36EquipIn(&c, s, part);
    }
    return c;
}

// ------------------------------------------------------------------------------------------------ the game's own parts
// The same as sdk/tools/make_characters.py does for the studio's: a part's picture is cut into the pieces that move by
// themselves, each one trimmed, mirrored (pictures look left, characters right) and put on a spot of the skeleton.

typedef struct Sheet { Image image; int x, y; } Sheet;   // a picture, and where its top left is

static Color At(const Sheet *s, int x, int y) {
    x -= s->x, y -= s->y;
    return x >= 0 && y >= 0 && x < s->image.width && y < s->image.height ? ((const Color *)s->image.data)[y * s->image.width + x] : BLANK;
}

static bool ColumnUsed(const Sheet *s, int x) {
    for (int y = 0; y < 32; y++)
        if (At(s, x, y).a) return true;
    return false;
}

static bool RowUsed(const Sheet *s, int y) {
    for (int x = 0; x < s->image.width; x++)
        if (At(s, x, y).a) return true;
    return false;
}

// Room for a w x h piece in ownArt, in rows as high as their tallest piece.
static Rectangle Room(int w, int h) {
    static int x = 1, y = 1, high = 0;
    if (x + w + 1 > CHAR_ATLAS_W) x = 1, y += high + 1, high = 0;
    if (h > high) high = h;
    if (!ownArt.data) ownArt = GenImageColor(CHAR_ATLAS_W, 64, BLANK);
    int need = ownArt.height;
    while (need < y + h + 1) need *= 2;
    if (need != ownArt.height) ImageResizeCanvas(&ownArt, CHAR_ATLAS_W, need, 0, 0, BLANK);
    Rectangle r = {(float)x, (float)y, (float)w, (float)h};
    x += w + 1;
    return r;
}

static void AddPiece(const Sheet *s, int x, int y, int w, int h, float px, float py, int spot) {   // px, py: the pivot
    int x0 = x + w, x1 = x, y0 = y + h, y1 = y;
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (At(s, i, j).a) {
                if (i < x0) x0 = i;
                if (i >= x1) x1 = i + 1;
                if (j < y0) y0 = j;
                y1 = j + 1;
            }
    if (x0 >= x1) return;   // nothing there
    w = x1 - x0, h = y1 - y0;
    Rectangle to = Room(w, h);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) ((Color *)ownArt.data)[((int)to.y + j) * CHAR_ATLAS_W + (int)to.x + i] = At(s, x1 - 1 - i, y0 + j);
    ownPieces = realloc(ownPieces, sizeof *ownPieces * (size_t)(ownPieceCount + 1));
    ownPieces[ownPieceCount++] = (Piece){(short)to.x, (short)(CHAR_ATLAS_H + (int)to.y), (unsigned char)w, (unsigned char)h, (float)x1 - px, py - (float)y0, (unsigned char)spot};
}

static void AddEyes(const Sheet *s) {   // tall pictures have two parts: the eye, and under it the iris, which takes the eyes' colour
    int w = s->image.width, h = s->image.height, gap = 0, iris = 0, irisRows = 0, white = -1;
    while (gap < h && RowUsed(s, gap)) gap++;
    for (int y = gap; y < h; y++)
        if (RowUsed(s, y)) iris = irisRows++ ? iris : y;
    for (int y = 0; y < gap; y++)
        for (int x = 0; x < w; x++)
            if (At(s, x, y).a && At(s, x, y).r > 60) white = y;
    for (int side = 0; side < 2; side++) {
        int eye = side ? SPOT_NEAR_EYE : SPOT_FAR_EYE, colour = side ? SPOT_NEAR_IRIS : SPOT_FAR_IRIS;
        if (irisRows) {
            AddPiece(s, 0, 0, w, gap, 1.5f, gap / 2.0f, eye);
            AddPiece(s, 0, iris, w, irisRows, 1.5f, iris + gap / 2.0f - (white + 1 - irisRows), colour);
        } else {
            AddPiece(s, 0, 0, w, h, w / 2.0f, h / 2.0f, colour);
        }
    }
}

static void AddClothes(const Sheet *s, bool armor) {   // on the 32x32 sheet, with 8 columns of margin on both sides
    int left = 10, right = 22;
    float side = armor ? 5.5f : 6.5f;
    for (int i = 10; i >= 9; i--)
        if (!ColumnUsed(s, i + 7)) left = i;
    for (int i = 24; i >= 21; i--)
        if (!ColumnUsed(s, i + 8)) right = i;
    AddPiece(s, 0, 0, left + 8, 32, side + 8, 13.5f, armor ? SPOT_FAR_SHOULDER : SPOT_FAR_SLEEVE);
    AddPiece(s, left + 8, 0, right - left, 32, 24, 16, armor ? SPOT_ARMOR : SPOT_SHIRT);
    AddPiece(s, right + 8, 0, 40 - right, 32, 40 - side, 13.5f, armor ? SPOT_NEAR_SHOULDER : SPOT_NEAR_SLEEVE);
}

static bool ReadPicture(const char *folder, const char *name, bool grey, Sheet *s) {
    const char *path = TextFormat("%s/%s.png", folder, name);
    *s = (Sheet){0};
    if (FileExists(path)) s->image = LoadImage(path);
    if (!s->image.data) {
        R36Log("parts: there is no picture %s", path);
        return false;
    }
    ImageFormat(&s->image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (s->image.width > 128 || s->image.height > 128) {
        R36Log("parts: %s is too big (%dx%d; at most 128x128, and a person is about 28 tall)", path, s->image.width, s->image.height);
        UnloadImage(s->image);
        return false;
    }
    Color *px = s->image.data;
    for (int i = 0; grey && i < s->image.width * s->image.height; i++) {   // hair takes the character's colour: greys, not too dark
        float v = (px[i].r * 299 + px[i].g * 587 + px[i].b * 114) / 1000.0f;
        v = v < 30 ? v : 255 * (0.35f + 0.65f * v / 255);
        px[i].r = px[i].g = px[i].b = (unsigned char)(v + 0.5f);
    }
    return true;
}

typedef struct PartLine {
    int slot, kind;
    char name[64], picture[128], behind[128], skirt[128], collar[128], labels[128];
    float atX, atY, pivotX, pivotY;
    bool pivot;
} PartLine;

// "name picture options..." -> *l. What is wrong with it, or NULL.
static const char *ReadLine(char *words, PartLine *l) {
    int n = 0;
    for (char *save, *w = strtok_r(words, " \t\r", &save); w; w = strtok_r(NULL, " \t\r", &save), n++) {
        if (strlen(w) >= sizeof l->behind) return "a word is too long";
        char *value = strchr(w, '=');
        if (n == 0) {
            if (strlen(w) >= sizeof l->name) return "the name is too long";
            strcpy(l->name, w);
        } else if (n == 1) strcpy(l->picture, w);
        else if (strcmp(w, "shield") == 0 && l->slot == R36_SLOT_HAND) l->kind = KIND_SHIELD;
        else if (strcmp(w, "bow") == 0 && l->slot == R36_SLOT_HAND) l->kind = KIND_BOW;
        else if (strcmp(w, "magic") == 0 && l->slot == R36_SLOT_HAND) l->kind = KIND_MAGIC;
        else if (strcmp(w, "open") == 0 && l->slot == R36_SLOT_HELMET) l->kind = KIND_OPEN;
        else if (strncmp(w, "at=", 3) == 0 && sscanf(value + 1, "%f,%f", &l->atX, &l->atY) == 2) continue;
        else if (strncmp(w, "pivot=", 6) == 0 && sscanf(value + 1, "%f,%f", &l->pivotX, &l->pivotY) == 2) l->pivot = true;
        else if (strncmp(w, "behind=", 7) == 0 && (l->slot == R36_SLOT_HAIR || l->slot == R36_SLOT_HELMET)) strcpy(l->behind, value + 1);
        else if (strncmp(w, "skirt=", 6) == 0 && l->slot == R36_SLOT_PANTS) strcpy(l->skirt, value + 1);
        else if (strncmp(w, "collar=", 7) == 0 && l->slot == R36_SLOT_BACK) strcpy(l->collar, value + 1);
        else if (strncmp(w, "labels=", 7) == 0) {
            strcpy(l->labels, value + 1);
            for (char *p = l->labels; *p; p++) if (*p == ',') *p = ' ';
        }
        else return TextFormat("'%s' is not an option of [%s]", w, SLOT_NAMES[l->slot]);
    }
    return n < 2 ? "it needs a name and a picture" : FindPart(l->name) >= 0 ? "there is a part with that name already" : NULL;
}

static bool AddOwnPart(const char *folder, const PartLine *l) {
    bool grey = l->slot == R36_SLOT_HAIR || l->slot == R36_SLOT_BEARD;
    Sheet s;
    if (!ReadPicture(folder, l->picture, grey, &s)) return false;
    int first = ownPieceCount, w = s.image.width, h = s.image.height;
    float px = l->pivot ? l->pivotX : w / 2.0f, py = l->pivot ? l->pivotY : h / 2.0f;
    switch (l->slot) {
        case R36_SLOT_EYES: AddEyes(&s); break;
        case R36_SLOT_SHIRT:
        case R36_SLOT_ARMOR:
        case R36_SLOT_PANTS:
            s.x = 8 + (int)l->atX, s.y = (int)l->atY;
            if (l->slot != R36_SLOT_PANTS) AddClothes(&s, l->slot == R36_SLOT_ARMOR);
            else AddPiece(&s, 0, 0, 24, 32, 20, 16.5f, SPOT_FAR_LEG), AddPiece(&s, 24, 0, 24, 32, 28, 16.5f, SPOT_NEAR_LEG);
            break;
        case R36_SLOT_HAND: AddPiece(&s, 0, 0, w, h, px, py, l->kind == KIND_SHIELD ? SPOT_HAND_SHIELD : SPOT_HAND); break;
        default:
            AddPiece(&s, 0, 0, w, h, px, py, l->slot == R36_SLOT_HAIR ? SPOT_HAIR : l->slot == R36_SLOT_BEARD ? SPOT_BEARD : l->slot == R36_SLOT_HELMET ? SPOT_HELMET : SPOT_BACK);
    }
    UnloadImage(s.image);
    bool ok = ownPieceCount > first;
    if (!ok) R36Log("parts: %s: its picture is empty", l->name);
    const char *second = l->behind[0] ? l->behind : l->skirt[0] ? l->skirt : l->collar;   // in another place of the drawing order
    if (ok && second[0] && (ok = ReadPicture(folder, second, grey, &s))) {
        int spot = l->skirt[0] ? SPOT_SKIRT : l->collar[0] ? SPOT_COLLAR : grey ? SPOT_HAIR_BEHIND : SPOT_HELMET_BEHIND;
        AddPiece(&s, 0, 0, s.image.width, s.image.height, l->behind[0] ? px : 16, l->behind[0] ? py : 16, spot);
        UnloadImage(s.image);
    }
    if (!ok) {
        ownPieceCount = first;
        return false;
    }
    char *name = malloc(strlen(l->name) + 1);   // (kept: R36PartName gives it out)
    own = realloc(own, sizeof *own * (size_t)(ownCount + 1));
    char *labels = malloc(strlen(l->labels) + 1);
    own[ownCount++] = (Part){strcpy(name, l->name), (unsigned char)l->slot, (unsigned char)l->kind, (short)(CHAR_PIECES + first), (short)(ownPieceCount - first),
                             strcpy(labels, l->labels)};
    return true;
}

static char **loaded;   // the parts files of the game
static int loadedCount;
const char *R36InternalPartsFile(int i) { return i >= 0 && i < loadedCount ? loaded[i] : NULL; }

bool R36LoadParts(const char *path) {
    for (int i = 0; path && i < loadedCount; i++)
        if (strcmp(loaded[i], path) == 0) return true;   // once is enough
    char *text = R36InternalLoadText(path);
    if (!text) {
        R36Log("parts: %s is not there", path ? path : "(null)");
        return false;
    }
    loaded = realloc(loaded, sizeof *loaded * (size_t)(loadedCount + 1));
    loaded[loadedCount++] = strcpy(malloc(strlen(path) + 1), path);
    char folder[512];
    snprintf(folder, sizeof folder, "%s", GetDirectoryPath(path));
    bool ok = true;
    int slot = -1, number = 0;
    for (char *line = text, *next; line; line = next) {
        number++;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        line[strcspn(line, "#")] = 0;
        line += strspn(line, " \t\r");
        if (!*line) continue;
        const char *wrong = NULL;
        if (*line == '[') {
            line[strcspn(line, "]")] = 0;
            for (slot = R36_SLOT_COUNT - 1; slot >= 0 && strcmp(SLOT_NAMES[slot], line + 1) != 0; slot--) {}
            if (slot < 0 || slot == R36_SLOT_OTHER_HAND || slot == R36_SLOT_MOUNT || slot == R36_SLOT_BODY) {
                slot = -1;
                wrong = "only [eyes] [hair] [beard] [shirt] [pants] [armor] [helmet] [back] [hand] (both hands)";
            }
        } else if (slot < 0) {
            wrong = "it is under no [slot]";
        } else {
            PartLine l = {.slot = slot};
            wrong = ReadLine(line, &l);
            if (!wrong && !AddOwnPart(folder, &l)) ok = false;
        }
        if (wrong) {
            R36Log("parts: %s, line %d: %s", path, number, wrong);
            ok = false;
        }
    }
    free(text);
    atlasVersion++;
    return ok;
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

// ------------------------------------------------------------------------------------------------------- the pose
// Where every node of the skeleton is at a moment of an animation: x' = a*x + c*y + x0, y' = b*x + d*y + y0, in art
// pixels from the feet (y down).

typedef struct Joint { float a, b, c, d, x, y; } Joint;

int R36InternalClipFor(const R36Character *c, int clip) {
    int weapon = c->parts[R36_SLOT_HAND] - 1, kind = IsPart(weapon) ? PartAt(weapon)->kind : KIND_PLAIN;
    if (kind != KIND_BOW && kind != KIND_MAGIC) return clip;
    if (strcmp(R36InternalClipData(clip)->name, "attack") == 0) return R36InternalClip(kind == KIND_BOW ? "attack_bow" : "attack_magic");
    if (strcmp(R36InternalClipData(clip)->name, "skill") == 0) return R36InternalClip(kind == KIND_BOW ? "skill_bow" : "skill_magic");
    return clip;
}

static void Pose(int clip, float time, bool mounted, Joint out[CHAR_NODES]) {
    float v[CHAR_NODES][5];
    for (int n = 0; n < CHAR_NODES; n++) {
        v[n][0] = NODES[n].x;
        v[n][1] = NODES[n].y;
        v[n][2] = NODES[n].angle;
        v[n][3] = v[n][4] = 1;
    }
    const Clip *a = R36InternalClipData(clip);
    float u = time > 0 ? time / a->seconds : 0;
    if (a->loop) u -= floorf(u);
    u = fminf(u, 1) * (float)a->steps;
    int step = u >= (float)a->steps ? a->steps - 1 : (int)u;
    for (int i = 0; i < a->trackCount; i++) {
        const Track *t = &a->tracks[i];
        if (mounted && t->node == CHAR_ROOT_NODE && t->channel == 1) continue;   // riders do not jump off
        const float *at = a->values + t->first + step;
        v[t->node][t->channel] = at[0] + (at[1] - at[0]) * (u - (float)step);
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
    bool bow = IsPart(weapon) && PartAt(weapon)->kind == KIND_BOW;
    if (bow) turned = false;   // archers always hold it in front
    int on = c->parts[R36_SLOT_HELMET] - 1;   // (a crown or a hairband leaves the hair as it is)
    bool helmet = IsPart(on) && PartAt(on)->kind != KIND_OPEN;
    for (int s = -1; s < R36_SLOT_COUNT; s++) {
        if (s == R36_SLOT_BODY) continue;   // drawn first, as s = -1
        int part = s < 0 ? (c->parts[R36_SLOT_BODY] > 0 ? c->parts[R36_SLOT_BODY] - 1 : CHAR_PARTS) : c->parts[s] - 1;   // -1: the body (a person's, if none)
        if (part != CHAR_PARTS && !IsPart(part)) continue;
        for (int p = PartAt(part)->first; p < PartAt(part)->first + PartAt(part)->count && n < CHAR_MAX_ITEMS; p++) {
            int spot = PieceAt(p)->spot;
            if (s == (bow ? R36_SLOT_HAND : R36_SLOT_OTHER_HAND)) spot = spot == SPOT_HAND_SHIELD ? SPOT_OTHER_HAND_SHIELD : SPOT_OTHER_HAND;
            int cut = 0, order = Order(spot, turned);
            if (s == R36_SLOT_HAIR && helmet) {   // only what is long enough to come out under it
                cut = (int)fmaxf(0, ceilf(PieceAt(p)->py + HAIR_CUT));
                if (cut >= PieceAt(p)->h) continue;
                if (order >= SPOTS[SPOT_HEAD].order) order = SPOTS[SPOT_HEAD].order - 1;   // behind the face: no fringe over it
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
        float x0 = -PieceAt(p)->px, y0 = cut - PieceAt(p)->py, x1 = x0 + PieceAt(p)->w, y1 = y0 + PieceAt(p)->h - cut;
        float u0 = PieceAt(p)->x, v0 = (float)(PieceAt(p)->y + cut), u1 = u0 + PieceAt(p)->w, v1 = (float)(PieceAt(p)->y + PieceAt(p)->h);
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
    if (ownArt.data) {
        ImageResizeCanvas(&img, CHAR_ATLAS_W, CHAR_ATLAS_H + ownArt.height, 0, 0, BLANK);
        memcpy((Color *)img.data + CHAR_ATLAS_W * CHAR_ATLAS_H, ownArt.data, sizeof(Color) * (size_t)(CHAR_ATLAS_W * ownArt.height));
    }
    return img;
}

int R36InternalCharacterAtlasVersion(void) { return atlasVersion; }

static Texture2D atlasTexture;
static int textureVersion;

void R36InternalCharacterClose(void) {   // the window is about to close
    if (atlasTexture.id) UnloadTexture(atlasTexture);
    atlasTexture = (Texture2D){0};
}

static bool AtlasTexture(void) {
    if (atlasTexture.id && textureVersion == atlasVersion) return true;
    if (!IsWindowReady()) return false;
    if (atlasTexture.id) {   // the game loaded more parts
        rlDrawRenderBatchActive();
        UnloadTexture(atlasTexture);
    }
    textureVersion = atlasVersion;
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
    for (int k = 0; k < PartAt(part)->count; k++) {
        int p = PartAt(part)->first + k;
        const Joint *m = &pose[SPOTS[PieceAt(p)->spot].node];
        at[k] = (Vector2){m->x - PieceAt(p)->px, m->y - PieceAt(p)->py};
        x0 = fminf(x0, at[k].x), y0 = fminf(y0, at[k].y);
        x1 = fmaxf(x1, at[k].x + PieceAt(p)->w), y1 = fmaxf(y1, at[k].y + PieceAt(p)->h);
    }
    return (Rectangle){x0, y0, x1 - x0, y1 - y0};
}

void R36InternalDrawPart(int part, float x, float y, float scale, float maxSize, const R36Character *c, Color tint) {
    if (!IsPart(part) || !AtlasTexture()) return;
    Joint pose[CHAR_NODES];
    Vector2 at[24];
    Pose(0, 0, false, pose);
    Rectangle r = PartBounds(part, pose, at);
    if (maxSize > 0) scale = fminf(scale, maxSize / fmaxf(r.width, r.height));
    for (int order = 0, last = -100000; order < PartAt(part)->count; order++) {   // back to front (a horse has 14 pieces)
        int next = -1;
        for (int k = 0; k < PartAt(part)->count; k++) {
            int o = SPOTS[PieceAt(PartAt(part)->first + k)->spot].order * 32 + k;
            if (o > last && (next < 0 || o < SPOTS[PieceAt(PartAt(part)->first + next)->spot].order * 32 + next)) next = k;
        }
        int p = PartAt(part)->first + next;
        last = SPOTS[PieceAt(p)->spot].order * 32 + next;
        DrawTexturePro(atlasTexture, (Rectangle){PieceAt(p)->x, PieceAt(p)->y, PieceAt(p)->w, PieceAt(p)->h},
                       (Rectangle){x + (at[next].x - r.x - r.width / 2) * scale, y + (at[next].y - r.y - r.height / 2) * scale,
                                   PieceAt(p)->w * scale, PieceAt(p)->h * scale},
                       (Vector2){0, 0}, 0, c ? ColorTint(tint, Tint(c, PieceAt(p)->spot)) : tint);
    }
}

void R36DrawPart(const char *part, float x, float y, float scale, Color tint) {
    int i = FindPart(part);
    if (i >= 0) R36InternalDrawPart(i, x, y, scale, 0, NULL, tint);
}

int R36InternalPartIndex(R36CharacterSlot slot, int index) { return NthPart(slot, index); }
