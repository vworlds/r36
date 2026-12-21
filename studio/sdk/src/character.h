// character.h - shared by character.c, character_editor.c and the tests. Not part of the public API.
#ifndef R36_CHARACTER_INTERNAL_H
#define R36_CHARACTER_INTERNAL_H

#include "r36_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

// A frame of a sheet, in art pixels. The feet are in the middle, CHAR_FEET from the top.
#define CHAR_CELL_W 80
#define CHAR_CELL_H 94
#define CHAR_FEET 72

Rectangle R36InternalCharacterBounds(const R36Character *c, const char *animation, float time);   // art pixels from the feet
Image R36InternalCharacterImage(const R36Character *c, int scale, const char *animations, int *firstFrames);
int R36InternalCharacterAnims(const char ***names);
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
