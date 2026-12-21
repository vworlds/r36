// r36_character.h - characters made of parts: a person with hair, clothes, armour, weapons, even a horse, who runs,
// fights and falls. Included by r36.h. Guide: r36 docs characters.
//
// A character is a small value (R36Character): design one in the character editor and load its file, or make one in
// code. Change what it wears whenever you like and make its sprites again:
//
//   R36Character hero;
//   R36LoadCharacter(&hero, "assets/characters/hero.json");
//   R36CharacterSheet(&hero, "hero", 3, NULL);            // makes the sheet "hero" and animations "hero.idle"...
//   R36Sprite *s = R36AddCharacter(400, 600, "hero");     // a sprite standing at 400, 600
//   R36Play(s, "hero.run");
//   ...
//   R36Equip(&hero, "fire_sword");                        // found a sword!
//   R36CharacterSheet(&hero, "hero", 3, NULL);            // every sprite of the sheet "hero" now wields it
#ifndef R36_CHARACTER_H
#define R36_CHARACTER_H

#include "raylib.h"
#include "r36_2d.h"
#include <stdbool.h>

#if defined(__cplusplus)
extern "C" {
#endif

// Where a part goes. Weapons, bows and shields are the same parts for both hands.
typedef enum R36CharacterSlot {
    R36_SLOT_EYES, R36_SLOT_HAIR, R36_SLOT_BEARD, R36_SLOT_SHIRT, R36_SLOT_PANTS, R36_SLOT_ARMOR,
    R36_SLOT_HELMET,       // while it is on, the hair does not show
    R36_SLOT_BACK,         // capes, quivers
    R36_SLOT_HAND,         // the weapon
    R36_SLOT_OTHER_HAND,   // a shield, or a second weapon
    R36_SLOT_MOUNT,        // a horse
    R36_SLOT_COUNT
} R36CharacterSlot;

// Copy it, compare it, keep it in a component or an array: it holds no memory of its own. All zero: a person with
// nothing on. Change the parts with the functions below, and the name and colours directly.
typedef struct R36Character {
    char name[32];
    short parts[R36_SLOT_COUNT];     // (internal) use R36Equip and R36Equipped
    Color skin, hair, eyes;          // `hair` is also the beard's; BLANK: the usual colour
} R36Character;

R36Character R36NewCharacter(void);      // dressed simply, no weapon
R36Character R36RandomCharacter(void);

// Puts a part on, by its name ("fire_sword", "red_cape"...), in the slot it belongs to: weapons in the hand, shields in
// the other one. It replaces what was there. False (and a log line): there is no such part. The names are in
// `r36 docs characters`, and the editor shows them.
bool R36Equip(R36Character *c, const char *part);
bool R36EquipIn(R36Character *c, R36CharacterSlot slot, const char *part);   // e.g. a dagger in the other hand
void R36Unequip(R36Character *c, R36CharacterSlot slot);
const char *R36Equipped(const R36Character *c, R36CharacterSlot slot);       // the part's name, or NULL

// All the parts there are, e.g. for a shop: for (int i = 0; i < R36PartCount(slot); i++) R36PartName(slot, i)
int R36PartCount(R36CharacterSlot slot);
const char *R36PartName(R36CharacterSlot slot, int index);
const char *R36SlotName(R36CharacterSlot slot);   // "hair", "hand"... as in the JSON files
// Draws a part by itself (a sword on the floor, a shop, an inventory), centred on x, y.
void R36DrawPart(const char *part, float x, float y, float scale, Color tint);

// ---------------------------------------------------------------------------------------------------------------
// Files: JSON. Characters that come with the game go in assets/; those the player makes go in "saves/..." (say
// "saves/hero.json"), a folder `r36 push` leaves alone. In browsers saves are kept in the browser. A missing or broken
// file returns false and leaves *c as it was.

bool R36LoadCharacter(R36Character *c, const char *path);
bool R36SaveCharacter(const R36Character *c, const char *path);
char *R36CharacterToJson(const R36Character *c);                  // to put in a file of your own; free() it
bool R36CharacterFromJson(R36Character *c, const char *json);

// ---------------------------------------------------------------------------------------------------------------
// Sprites. Animations: "idle", "run", "stun" (they repeat), "attack" (swords, axes...), "attack_bow", "attack_magic",
// "skill", "skill_bow", "skill_magic" (stronger attacks) and "death" (they play once). Characters look right: set
// sprite->flipX to look left.

// Makes (or makes again) the sheet `key` and its animations "<key>.idle", "<key>.run"... Sprites that already use the
// sheet show the new look at once. scale: screen pixels per pixel of the art, 1 to 8 (at 3 a person is about 100
// pixels tall). animations: the ones you need, e.g. "idle run attack" (NULL: all of them); fewer are faster to make and
// take less memory. Call it when something changed, not every frame.
bool R36CharacterSheet(const R36Character *c, const char *key, int scale, const char *animations);

// A sprite of that sheet with its feet at x, y, playing "<key>.idle".
R36Sprite *R36AddCharacter(float x, float y, const char *key);
// Turns on its physics body, as wide and tall as the person (not the whole frame, which has room for a swung sword).
void R36CharacterBody(R36Sprite *s);

// Without a sheet: draws the character now, in draw() or an R36Drawing, with its feet at x, y. For a menu, or to have
// many different characters without a sheet each. time: seconds since the animation started.
// flipX: it turns round to look left, so what it holds behind it is now in front (a sprite's flipX only mirrors it).
void R36DrawCharacter(const R36Character *c, const char *animation, float time, float x, float y, float scale, bool flipX);
float R36CharacterAnimSeconds(const char *animation);   // how long an animation lasts (0: no such animation)

// ---------------------------------------------------------------------------------------------------------------
// The character editor, inside your game: one call opens it over the whole screen. Like the on-screen keyboard, it takes
// the buttons while it is open and the game goes on behind it (R36Pause(true) stops it). The cross
// moves (up to the menu of categories, down into one), A puts on, X clears the category, B goes back,
// L1 turns the character round, START is done.
//   if (R36ButtonPressed(R36_Y)) R36CharacterEditorOpen(&hero, 0);
//   if (R36CharacterEditorResult() == R36_EDITOR_DONE) {           // reported once
//       R36SaveCharacter(&hero, "saves/hero.json");
//       R36CharacterSheet(&hero, "hero", 3, NULL);
//   }

typedef enum R36EditorState {
    R36_EDITOR_CLOSED,      // not open (and nothing new to report)
    R36_EDITOR_OPEN,
    R36_EDITOR_DONE,        // the player finished: the changes are in the character
    R36_EDITOR_CANCELLED,   // the character is as it was
} R36EditorState;

// What the player may not change: weapons and armour they have to find first, for example.
enum {
    R36_EDITOR_NO_WEAPONS = 1,   // both hands
    R36_EDITOR_NO_ARMOR = 2,     // armour and helmets
    R36_EDITOR_NO_MOUNT = 4,
    R36_EDITOR_NO_NAME = 8,
};

void R36CharacterEditorOpen(R36Character *c, int flags);   // c: the start and the result; keep it alive meanwhile
R36EditorState R36CharacterEditorResult(void);
bool R36CharacterEditorIsOpen(void);

#if defined(__cplusplus)
}
#endif

#endif
