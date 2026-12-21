// character.h - shared by character.c, actor.c, character_editor.c and the tests. Not part of the public API.
#ifndef R36_CHARACTER_INTERNAL_H
#define R36_CHARACTER_INTERNAL_H

#include "r36_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

// Animations by number. "attack" and "skill" become the bow's or the staff's when that is what it holds.
int R36InternalClip(const char *name);   // -1: there is none
int R36InternalClipFor(const R36Character *c, int clip);
const char *R36InternalClipName(int clip);
float R36InternalClipSeconds(int clip);
bool R36InternalClipLoops(int clip);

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

int R36InternalPartIndex(R36CharacterSlot slot, int index);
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
