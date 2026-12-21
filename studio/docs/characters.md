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

- **What it does, until you say another:** `idle walk run jump fall duck cheer stun`. (`jump` is the way up:
  `R36Act(hero, !hero->body.onFloor ? (hero->body.vy < 0 ? "jump" : "fall") : x != 0 ? "run" : "idle")`.) They only change the
  picture: moving it, and a lower body while it ducks (`R36SetBodySize`), is the game's.
- **Once, over that:** `attack skill hurt wave death`. Saying `run` meanwhile does not interrupt them; another of these does.
  The attack is the right one for what it holds: a swing, a bow shot or a spell. (`attack_bow attack_magic skill_bow
  skill_magic` ask for one in particular, say a spell with empty hands.) `skill` is a bigger attack that jumps by itself.
  After `death` it stays down until `R36StopAct(hero)`.
- **Slower, faster:** `R36SetActSpeed(hero, 1.5f)`.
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

## Animations of your own

An animation is a few poses of the skeleton, in numbers: nothing to draw, and it works with everything a character can wear.
Write them in `assets/characters/animations.json`, load it once in `init`, and use their names:

```json
{ "type": "r36-animations",
  "animations": {
    "bow_down": { "seconds": 1.0, "poses": [
      { "at": 0 },
      { "at": 0.3, "body_lean": 25, "head_lean": 20, "near_arm": -30 },
      { "at": 0.7, "body_lean": 25, "head_lean": 20, "near_arm": -30 },
      { "at": 1.0, "body_lean": 0, "head_lean": 0, "near_arm": 0 } ] } } }
```

```c
R36LoadAnimations("assets/characters/animations.json");
R36Act(king, "bow_down");
```

- `at`: seconds from the start. r36 moves smoothly from pose to pose. A pose only says what changes: a joint it does not name
  goes on towards the next pose that does. What the first pose does not name starts as when standing.
- `"repeat": true`: goes on until another is asked for; the last pose leads back to the first by itself.
  `"stay": true`: plays once and keeps the last pose until `R36StopAct` (sitting down, sleeping).
  `"horse": "run"`: under a rider the horse gallops (otherwise it stands).
- **Turns**, in degrees from how it stands: `whole_lean body_lean head_lean` lean forward; `near_arm far_arm near_foot far_foot`
  swing forward (an arm: 90 points ahead, 180 up; a foot: 30 is a step); `cape` flies back. Negative: the other way.
- **Distances**, in art pixels (a person is 28 tall): each of `whole body head near_arm far_arm near_foot far_foot` with
  `_forward` and `_lift`, such as `whole_lift` (the jump of a cheer) or `body_lift` (-3: ducking).
- `eyes`: 1 open, 0 shut.
- "near" is the arm in front, which holds the shield; "far" holds the weapon, and lifting it turns the weapon with it (0 points
  ahead and up, 45 straight up). Arms and legs have no elbows or knees. A raised near arm covers the face unless it moves
  back a little: `"near_arm": 235, "near_arm_forward": -4, "near_arm_lift": 3.5`.
- Animations with the name of another replace it: a sneakier `walk` for the whole game, say.
- **Look at it while you work:** `r36 characters` in the game's folder shows the game's animations too, after the others (Y
  goes to the next). The studio's own ones, at the end of this guide, are good examples to start from.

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
