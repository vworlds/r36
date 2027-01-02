// r36_character.h - characters made of parts: a person with hair, clothes, armour, weapons, even a horse, who runs,
// fights and falls. Included by r36.h. Guide: r36 docs characters.
//
// Design one in the character editor, add it to the scene and say what it does; r36 composes and animates it. There are
// no sheets to make, and what it wears can change at any moment:
//
//   R36Sprite *hero = R36AddActor(400, 600, "assets/characters/hero.json");   // its feet at 400, 600
//   R36EnableBody(hero);                              // a sprite like the others: bodies, groups, camera, tweens...
//   R36Act(hero, moving ? "run" : "idle");            // every frame: what it does
//   if (R36ButtonPressed(R36_A)) R36Act(hero, "attack");      // once, and then back to running
//   R36Equip(hero->character, "fire_sword");          // found a sword! It holds it from now on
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
    R36_SLOT_HELMET,       // under it only long hair shows (crowns, hairbands and veils leave it all)
    R36_SLOT_BACK,         // capes, quivers
    R36_SLOT_HAND,         // the weapon
    R36_SLOT_OTHER_HAND,   // a shield, or a second weapon
    R36_SLOT_MOUNT,        // a horse
    R36_SLOT_BODY,         // what it is: "skeleton", "goblin"...; nothing: a person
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
// Labels say what kind of thing a part is, so that a game offers only some: weapon, blade, axe, mace, spear, bow, magic,
// shield, quiver, cape, horn, armor (also on war helmets), hat, creature; and every part has its slot's name as a label
// ("hair", "shirt"...). A part may have several. The game's own parts get theirs in their parts.txt (labels=a,b).
bool R36PartHasLabel(const char *part, const char *label);
const char *R36PartLabels(const char *part);      // "weapon bow" (without the slot's name), or ""
// Draws a part by itself (a sword on the floor, a shop, an inventory), centred on x, y.
void R36DrawPart(const char *part, float x, float y, float scale, Color tint);

// Parts of this game's own: a text file that lists them, with their PNGs in the same folder ("Parts of your game's own" in
// `r36 docs characters`). Load it once, in init, before the characters that wear them; then their names work like the
// others. In "assets/characters/parts.txt" the Character Maker (`r36 characters`) has them too. R36RandomCharacter does not
// pick them. False (and log lines): something in it could not be used; the rest is there.
bool R36LoadParts(const char *path);

// ---------------------------------------------------------------------------------------------------------------
// Files: JSON. Characters that come with the game are in assets/: R36LoadCharacter(&c, "assets/characters/hero.json").
// One the player makes is saved like everything else, with r36.h's saving functions:
//
//     char *json = R36CharacterToJson(&hero);                       // save
//     R36SaveFile("hero.json", json, (int)strlen(json));
//     free(json);
//
//     char *json = (char *)R36LoadFile("hero.json", NULL);          // load: NULL when the player made none yet
//     if (json) R36CharacterFromJson(&hero, json);
//     free(json);
//
// A missing or broken file returns false and leaves *c as it was.

bool R36LoadCharacter(R36Character *c, const char *path);
char *R36CharacterToJson(const R36Character *c);                  // free() it
bool R36CharacterFromJson(R36Character *c, const char *json);

// ---------------------------------------------------------------------------------------------------------------
// Actors: characters in the 2D layer. An actor is an R36Sprite whose x, y are its feet: move it, give it a body, put it in
// groups, follow it with the camera, tween it, fade it, destroy it. It looks right; flipX turns it round, and then what
// one hand held behind it is in front.

// path: a character file, or NULL (or a file that is not there): someone dressed simply. To use a character of your own:
// *sprite->character = c. It is drawn at scale 3 (about 85 pixels tall; 1 in pixel-art games): change scaleX and scaleY.
// path may also be a skeleton file (type "r36-skeleton": a creature cut from a picture and moved by bones, with its own
// moves; see `r36 docs characters`): the same actor, acting the same way, but sprite->character is NULL.
R36Sprite *R36AddActor(float x, float y, const char *path);
void R36SetActorSkin(R36Sprite *actor, const char *skin);   // a skeleton's other picture, by its name in "skins"

// What it does. "idle", "walk", "run", "jump" (going up), "fall", "duck", "cheer" and "stun" go on until you say another
// one, so it is fine to call this every frame. "attack", "skill" (a bigger attack), "hurt", "wave" and "death" play once
// over it: R36Act(hero, "run") does not interrupt them (another of these does), and when
// they end it goes on with what it was doing; after "death" it stays down until R36StopAct. The attack is the right one
// for what it holds (a sword, a bow, a staff); "attack_bow", "attack_magic", "skill_bow", "skill_magic" ask for one.
void R36Act(R36Sprite *actor, const char *what);
void R36StopAct(R36Sprite *actor);              // stops at once and stands (also gets up after "death")
void R36SetActSpeed(R36Sprite *actor, float speed);   // 1: normal
float R36ActTime(const R36Sprite *actor);       // seconds since it began what it is doing (for the moment a blow lands)
// actor->anim: what it is doing now, e.g. "attack". R36AnimDone(actor): the last attack, skill or death has ended.
// A move an actor does not have becomes the nearest one it has: run -> walk, walk -> fly (for flying creatures),
// hurt_back -> hurt, skill -> attack, fly_back/fly_up/fly_down -> fly, rise_move -> rise, and rise, fall, jump, land,
// fly -> idle.

// More animations, for this game: a JSON file of poses (the format, with all the joints, is in `r36 docs characters`). Load
// it once, in init; then use their names like the others. One with the name of another replaces it. In
// "assets/characters/animations.json", the Character Maker (`r36 characters`) shows them too. False (and a log line): no
// animation could be read.
bool R36LoadAnimations(const char *path);
int R36AnimationCount(void);
const char *R36AnimationName(int index);

// Outside the 2D layer: draws a character now, in draw() or an R36Drawing, with its feet at x, y. For a menu, or a game
// that keeps its own characters. time: seconds since the animation started.
void R36DrawCharacter(const R36Character *c, const char *animation, float time, float x, float y, float scale, bool flipX);
float R36CharacterAnimSeconds(const char *animation);   // how long an animation lasts (0: no such animation)

// ---------------------------------------------------------------------------------------------------------------
// The character editor, inside your game: one call opens it over the whole screen. Like the on-screen keyboard, it takes
// the buttons while it is open and the game goes on behind it (R36Pause(true) stops it). The cross
// moves (up to the menu of categories, down into one), A puts on, X clears the category, B goes back,
// L1 turns the character round, START is done.
//   if (R36ButtonPressed(R36_Y)) R36CharacterEditorOpen(&hero, 0);
//   if (R36CharacterEditorResult() == R36_EDITOR_DONE) {           // reported once
//       ... save it: see "Files" above
//       *actor->character = hero;                                 // (or open it on actor->character itself)
//   }

typedef enum R36EditorState {
    R36_EDITOR_CLOSED,      // not open (and nothing new to report)
    R36_EDITOR_OPEN,
    R36_EDITOR_DONE,        // the player finished: the changes are in the character
    R36_EDITOR_CANCELLED,   // the character is as it was
} R36EditorState;

// What the game offers, by label (R36PartHasLabel; a page's labels are its slot's name, "skin" and "name"), and what
// the player has. Texts with spaces between, copied when it opens. All NULL: everything.
//
//     R36CharacterEditorOpenWith(&hero, (R36EditorOptions){.hide = "weapon armor body mount", .owned = ownedParts});
//
// hide "weapon" leaves out swords, bows and quivers wherever they are; "hand other_hand" the two pages of the hands.
// A part the player does not have shows a lock: it can be tried on, and comes off when the player finishes. What the
// character wears when it opens is the player's. The editor's texts are in the language of R36SetLanguage; the names of
// the game's own parts come from a file next to its parts.txt (parts.es.txt: lines "<name> = <text>").
typedef struct R36EditorOptions {
    const char *show;    // labels: only parts and pages with one of them ("hair shirt pants skin name")
    const char *hide;    // labels: no part or page with one of them
    const char *owned;   // part names: the others are locked ("red_cape tiara ..."). NULL: the player has everything
} R36EditorOptions;

void R36CharacterEditorOpenWith(R36Character *c, R36EditorOptions options);   // c: the start and the result; keep it alive

// Going away (use the labels above): each flag hides its pages.
enum {
    R36_EDITOR_NO_WEAPONS = 1,   // hide "hand other_hand"
    R36_EDITOR_NO_ARMOR = 2,     // hide "armor helmet"
    R36_EDITOR_NO_MOUNT = 4,     // hide "mount"
    R36_EDITOR_NO_NAME = 8,      // hide "name"
    R36_EDITOR_NO_BODY = 16,     // hide "body"
};

void R36CharacterEditorOpen(R36Character *c, int flags);
R36EditorState R36CharacterEditorResult(void);
bool R36CharacterEditorIsOpen(void);

#if defined(__cplusplus)
}
#endif

#endif
