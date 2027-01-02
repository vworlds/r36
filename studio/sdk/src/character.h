// character.h - shared by character.c, actor.c, character_editor.c and the tests. Not part of the public API.
#ifndef R36_CHARACTER_INTERNAL_H
#define R36_CHARACTER_INTERNAL_H

#include "r36_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

// Animations by number (animations.c). A track moves one thing of one node: steps + 1 values, from values[first].
typedef struct Track { unsigned char node, channel; short first; } Track;   // channel: 0 x, 1 y, 2 angle, 3 scale x, 4 scale y
typedef struct Clip {
    const char *name;
    float seconds;
    int steps, trackCount;
    bool loop, stays, owned;   // stays: when it ends, it keeps its last pose; owned: tracks and values are its own
    const Track *tracks;
    const float *values;
} Clip;
int R36InternalClip(const char *name);   // -1: there is none
const Clip *R36InternalClipData(int clip);
int R36InternalClipFor(const R36Character *c, int clip);   // "attack" and "skill": the bow's or the staff's if it holds one

// A character's picture, in two steps: the pieces it is made of, back to front (they change only with what it wears and
// the side it is seen from), and where each one is at a moment of an animation.
#define CHAR_MAX_ITEMS 64
typedef struct CharItem { short piece, order; unsigned char spot, cut; } CharItem;   // cut: rows left out at the top
typedef struct CharQuad {
    Vector2 p[4], uv[4];   // corners (counter-clockwise from the top left): art pixels from the feet, atlas pixels
    Color tint;
} CharQuad;
int R36InternalCharacterItems(const R36Character *c, bool turned, CharItem *items);
void R36InternalCharacterQuads(const R36Character *c, const CharItem *items, int n, int clip, float time, bool turned, CharQuad *out);
Image R36InternalCharacterAtlas(void);
int R36InternalCharacterAtlasVersion(void);   // another one: the atlas has grown (R36LoadParts), make its texture again

int R36InternalPartIndex(R36CharacterSlot slot, int index);
bool R36InternalHasWord(const char *list, const char *word);   // is the word in "a b c"?
const char *R36InternalPartsFile(int i);   // the i-th file R36LoadParts read, or NULL
// locale.c: the studio's own texts in the language set (R36SetLanguage)
const char *R36InternalText(const char *english);   // itself when the language has none
void R36InternalNameText(const char *kind, const char *id, char *out, size_t size);   // ("part", "fire_sword") -> its name; else "Fire sword"
void R36InternalDrawPart(int part, float x, float y, float scale, float maxSize, const R36Character *c, Color tint);
// (maxSize 0: any size; c: takes its hair and eye colours, or NULL)

#define R36_CHAR_COLORS 10
extern const Color R36_CHAR_SKINS[R36_CHAR_COLORS], R36_CHAR_HAIRS[R36_CHAR_COLORS], R36_CHAR_EYES[R36_CHAR_COLORS];
// character_editor.c: one frame of input, as r36.c gives it (tests)
bool R36InternalCharacterEditorUpdate(const bool *down, const bool *prev, Vector2 stick, float dt);

#ifdef __cplusplus
}
#endif

#endif
