# Characters: people made of parts

A character is a person put together from parts: eyes, hair, clothes, armour, a helmet, a cape, weapons, a shield, even a
horse. All of them share one skeleton, so everyone can stand, run, fight and fall whatever they wear. You keep the character
in memory as a small value; when it finds a sword you equip the sword and make its sprites again.

## Make one

- **With the kid, in the editor:** `r36 characters` (in the game's folder) opens the Character Maker on the laptop; what they
  save goes to the game's `assets/characters/<name>.json`. The console has the same app in its menu: `r36 characters pull`
  brings those characters into the game.
- **In code:** `R36NewCharacter()` and `R36Equip(&c, "steel_armor")`, or `R36RandomCharacter()` for a crowd. The parts'
  names are at the end of this guide (`r36 docs characters`).

The file is plain JSON, easy to write by hand too. Leave out what it does not wear; the colours are optional:

```json
{ "type": "r36-character", "version": 1, "name": "Ana",
  "colors": { "skin": "#e8b88a", "hair": "#d66230", "eyes": "#3464c8" },
  "parts": { "eyes": "eyes_4", "hair": "hair_3", "shirt": "blue_coat", "pants": "brown_pants" } }
```

Slots: `eyes hair beard shirt pants armor helmet back hand other_hand mount`.

## Put it in the game

```c
static R36Character hero;       // what the hero looks like and carries
static R36Sprite *sprite;

static void Create(void) {      // a scene's create
    if (!R36LoadCharacter(&hero, "assets/characters/ana.json")) hero = R36NewCharacter();
    R36CharacterSheet(&hero, "hero", 3, "idle run attack death");
    sprite = R36AddCharacter(200, 600, "hero");    // its feet at 200, 600
    R36CharacterBody(sprite);                      // physics, as big as the person
}

static void PickUpSword(void) {
    R36Equip(&hero, "fire_sword");
    R36CharacterSheet(&hero, "hero", 3, "idle run attack death");   // the sprite holds it from now on
    R36PlaySfx(R36_SFX_POWERUP);
}
```

Then it is a sprite like any other: `R36Play(sprite, "hero.run")`, `sprite->flipX = true` to look left (characters look
right), `R36AnimDone(sprite)` at the end of an attack.

- **Animations:** `idle run stun` repeat; `attack attack_bow attack_magic skill skill_bow skill_magic death` play once. Use
  `attack` for swords, axes and spears, `attack_bow` with bows, `attack_magic` with staffs and wands. The `skill` ones are
  bigger and jump by themselves. For walking, play `run` at a lower speed; for jumping, `run` or `idle` in the air.
- **One key per look.** Enemies that look the same share a sheet: call `R36CharacterSheet` once, then `R36AddCharacter` for
  each. Different looks need different keys.
- **Equip in the right place:** a shield goes to the other hand by itself. A second weapon: `R36EquipIn(&hero,
  R36_SLOT_OTHER_HAND, "dagger")`. Under a helmet only long hair shows, at the neck; it
  is all back when the helmet comes off. Take things off with `R36Unequip`.
- **What does it hold?** `R36Equipped(&hero, R36_SLOT_HAND)` gives the name (or NULL), handy for damage tables.
- **Items on the floor, shops, inventories:** `R36DrawPart("fire_sword", x, y, 3, WHITE)` in an `R36Drawing` or `draw`.
- **Horses:** `R36Equip(&hero, "white_horse")`, and it rides; `R36Unequip(&hero, R36_SLOT_MOUNT)` to get off.
- **Pixel-art games** (a small canvas such as 320x240 with `.pixelArt = true`): scale 1.

## Speed

Making a sheet takes a moment on the console: at scale 3, about 75 ms for three animations and 200 ms for all ten. So call
it when something changes (a pickup, a new level), not every frame, and name only the animations the game uses
(`"idle run attack"`). It also saves memory: a sheet with all of them at scale 3 takes about 26 MB. For many different people on screen at once, `R36DrawCharacter` draws one without any sheet (about 20
small quads from one texture) from an `R36Drawing`.

## The editor inside the game

One call opens it over the game, like the on-screen keyboard. It takes the buttons until the player is done:

```c
if (R36ButtonPressed(R36_Y)) R36CharacterEditorOpen(&hero, R36_EDITOR_NO_WEAPONS);   // weapons must be found
if (R36CharacterEditorResult() == R36_EDITOR_DONE) {
    R36SaveCharacter(&hero, "saves/hero.json");
    R36CharacterSheet(&hero, "hero", 3, "idle run attack death");
}
```

Characters the player makes go in `saves/` (in browsers they are kept in the browser): `r36 push` never deletes that folder. At the
start of the game, try `saves/hero.json` first and then the one in `assets/`.

## Adding parts to the studio

The art is in `sdk/characters/art/`, listed in `sdk/characters/parts.txt` (the format is explained there). Put the PNG in,
add its line, run `sdk/tools/make_characters.py` and check it in the editor. Never rename a part: saved characters use the names.
