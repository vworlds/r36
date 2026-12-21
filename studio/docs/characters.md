# Characters: people made of parts

A character is a person put together from parts: eyes, hair, clothes, armour, a helmet, a cape, weapons, a shield, even a
horse. All of them share one skeleton, so everyone can stand, run, fight and fall whatever they wear. Your game says where a
character is and what it does; r36 composes and animates it. There are no sprite sheets to make or load.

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
static R36Sprite *hero;

static void Create(void) {      // a scene's create
    hero = R36AddActor(200, 600, "assets/characters/ana.json");   // its feet at 200, 600
    R36EnableBody(hero);                                          // physics, as big as the person
    R36CameraFollow(hero, 0.1f);
}

static void Update(float dt) {
    float x = R36Stick(0).x;
    hero->body.vx = x * 260;
    if (x != 0) hero->flipX = x < 0;                 // characters look right; flipX turns them round
    R36Act(hero, x != 0 ? "run" : "idle");           // fine to say every frame
    if (R36ButtonPressed(R36_A)) R36Act(hero, "attack");   // once, and then back to what it was doing
}

static void PickUpSword(void) {
    R36Equip(hero->character, "fire_sword");         // it holds it from now on
    R36PlaySfx(R36_SFX_POWERUP);
}
```

An actor is an `R36Sprite`: bodies, colliders, groups, tweens, `depth`, `tint`, `alpha`, `angle` and `R36Destroy` work as with
any other. `scaleX` and `scaleY` start at 3 (a person about 85 pixels tall), or 1 in pixel-art games; set them before
`R36EnableBody`.

- **What it does:** `idle run stun` go on until you say another. `attack skill death` play once over it, and saying `run`
  meanwhile does not interrupt them. The attack is the right one for what it holds: a swing, a bow shot or a spell.
  (`attack_bow attack_magic skill_bow skill_magic` ask for one in particular, say a spell with empty hands.) `skill` is a
  bigger attack that jumps by itself. After `death` it stays down until `R36StopAct(hero)`.
- **Walking, jumping:** `R36SetActSpeed(hero, 0.5f)` makes `run` a walk; in the air, `run` or `idle`.
- **When the blow lands:** `hero->anim` is what it is doing and `R36ActTime(hero)` for how long, so hit when `anim` is
  `"attack"` and the time passes 0.15 or so (once per attack). `R36AnimDone(hero)`: the last attack, skill or death has ended.
- **A crowd:** `R36AddActor(x, y, NULL)` and then `*sprite->character = R36RandomCharacter()`. Everyone can look different:
  it costs no more. The console draws 60 of them at 60 fps. Keep them at the same `depth`.
- **Equip in the right place:** a shield goes to the other hand by itself. A second weapon: `R36EquipIn(hero->character,
  R36_SLOT_OTHER_HAND, "dagger")`. Under a helmet only long hair shows, at the neck; it is all back when the helmet comes
  off. Take things off with `R36Unequip`.
- **What does it hold?** `R36Equipped(hero->character, R36_SLOT_HAND)` gives the name (or NULL), handy for damage tables.
- **Items on the floor, shops, inventories:** `R36DrawPart("fire_sword", x, y, 3, WHITE)` in an `R36Drawing` or `draw`.
- **Horses:** `R36Equip(hero->character, "white_horse")`, and it rides; `R36Unequip(hero->character, R36_SLOT_MOUNT)` to get
  off. The body stays the person's: make it bigger with `R36SetBodySize` if the horse should bump into things too.
- **Games without the 2D layer** (Flecs, or their own drawing): keep an `R36Character` (a plain value) wherever you like and
  call `R36DrawCharacter(&c, "run", time, x, y, 3, lookingLeft)` in `draw`.

## The editor inside the game

One call opens it over the game, like the on-screen keyboard. It takes the buttons until the player is done:

```c
if (R36ButtonPressed(R36_Y)) R36CharacterEditorOpen(hero->character, R36_EDITOR_NO_WEAPONS);   // weapons must be found
if (R36CharacterEditorResult() == R36_EDITOR_DONE) R36SaveCharacter(hero->character, "saves/hero.json");
```

Characters the player makes go in `saves/` (in browsers they are kept in the browser): `r36 push` never deletes that folder. At the
start of the game, add the actor from `assets/` and then `R36LoadCharacter(hero->character, "saves/hero.json")`: without that
file it changes nothing.

## Adding parts to the studio

The art is in `sdk/characters/art/`, listed in `sdk/characters/parts.txt` (the format is explained there). Put the PNG in,
add its line, run `sdk/tools/make_characters.py` and check it in the editor. Never rename a part: saved characters use the names.
