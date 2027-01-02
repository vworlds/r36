# Characters: people made of parts

A character is a person put together from parts: eyes, hair, clothes, armour, a helmet, a cape, weapons, a shield, even a
horse. All of them share one skeleton, so everyone can stand, run, fight and fall whatever they wear. Your game says where a
character is and what it does; r36 composes and animates it. There are no sprite sheets to make or load.
Monsters and animals that are not people are skeleton actors: see "Creatures with bones" below.

## Make one

- **With the kid, in the editor:** `r36 characters` (in the game's folder) opens the Character Maker on the laptop; what they
  save goes to the game's `assets/characters/<name>.json`. The console has the same app in its menu: `r36 characters pull`
  brings those characters into the game.
- **One file, on the laptop:** `r36 characters assets/characters/hero.json` opens that character, from any folder, and saves it
  back there. It works with the mouse: click a category, a colour or a part to use it, the wheel shows more parts, and
  the hints at the bottom are buttons. A name can be typed on the real keyboard. Character files can also be dropped on
  the list of characters. Closing the window with changes asks first.
  The + after the colours of the hair, eyes and skin mixes any other colour (or takes its code, `#c8642c`) and keeps the
  ones used often, for every character (`~/.local/share/r36/colors.txt`; in a game, `saves/colors.txt`). (Agents: with `--bg --sim=<name>` it is a
  simulator like any other, and `r36 input --sim=<name> "click 550 154"` clicks.)
- **In code:** `R36NewCharacter()` and `R36Equip(&c, "steel_armor")`, or `R36RandomCharacter()` for a crowd. The parts'
  names are at the end of this guide (`r36 docs characters`).

The file is plain JSON, easy to write by hand too. Leave out what it does not wear; the colours are optional:

```json
{ "type": "r36-character", "version": 1, "name": "Ana",
  "colors": { "skin": "#e8b88a", "hair": "#d66230", "eyes": "#3464c8" },
  "parts": { "eyes": "eyes_4", "hair": "hair_3", "shirt": "blue_coat", "pants": "brown_pants" } }
```

Slots: `eyes hair beard shirt pants armor helmet back hand other_hand mount body`.

**Gowns:** a bodice and a skirt of the same name (`"shirt": "royal_bodice", "pants": "royal_skirt"`), or any mix of them with the other
shirts. Skirts are with the pants, crowns, hairbands and veils with the helmets, long capes and mantles with the capes.

**Creatures that wear things:** `"body": "skeleton"` (or `zombie goblin orc gnoll`) instead of a person, with the same
clothes, weapons and moves. They have eyes and colours of their own: leave out `eyes`, `hair` and the `skin` colour (another
skin shifts their colours, for a blue goblin). In code: `R36Equip(&c, "goblin")`. `R36RandomCharacter` only makes people, and
hiding the label `body` keeps creatures out of the editor when the player opens it in the game.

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

## Creatures with bones (skeleton actors)

Monsters, animals and anything that is not a person: a picture of loose body parts, cut into triangles that follow bones.
The same `R36AddActor` makes one from a skeleton file, and it acts like a character (`R36Act`, `R36StopAct`,
`R36ActTime`, `R36AnimDone`, `anim`, flipX, tint, alpha, bodies, tweens); `sprite->character` is NULL.

```c
R36Sprite *blob = R36AddActor(400, 300, "assets/creatures/blob/blob.json");   // feet (the point 0, 0 of the file) at 400, 300
R36Act(blob, "walk");
R36SetActorSkin(blob, "red");                                                 // another picture with the same layout
```

Moves have the characters' names, so a game says the same thing to any actor: idle, walk, run, attack, skill, death (it
stays down), hurt, hurt_back, jump (the crouch before leaving the ground), rise, fall, land, fly, fly_back, fly_up,
fly_down, hide, show; and any of its own. A move it lacks becomes the nearest it has (run -> walk, walk -> fly for
creatures that only fly, hurt_back -> hurt, skill -> attack, fly_* -> fly, rise_move -> rise,
rise/fall/jump/land/fly -> idle); otherwise nothing changes.

The file (`"type": "r36-skeleton"`), in art pixels with y down and angles in degrees clockwise:

```json
{
  "type": "r36-skeleton", "version": 1, "name": "blob",
  "image": "green.png", "skins": {"green": "green.png", "red": "red.png"},
  "bones": [{"name": "root"}, {"name": "body", "parent": "root", "y": -8},
            {"name": "arm", "parent": "body", "x": 5, "angle": 60}],
  "mesh": {"vertices": [[16, 0, 1, 2, 0, -1.5, 1], ...], "triangles": [0, 1, 2, ...], "pieces": [[0, 2], [2, 2]]},
  "start": ["idle"],
  "clips": {
    "idle": {"seconds": 1.2, "repeat": true, "bones": {"body": {"y": [[0, -8], [0.6, -9], [1.2, -8]]}}},
    "attack": {"seconds": 0.5, "bones": {"arm": {"angle": [[0, 60], [0.15, -80], [0.5, 60]]}},
               "order": [[0.2, [1, 0]], [0.45, [0, 1]]]},
    "flap": {"seconds": 0.4, "repeat": true, "layer": 1, "bones": {"arm": {"sx": [[0, 1, "step"], [0.2, 0, "step"]]}}}
  }
}
```

- **Bones**: parents first; `x y angle sx sy` from the parent (defaults 0 0 0 1 1). A negative `sx`/`sy` mirrors, 0 hides.
- **Mesh**: each vertex is `u, v` (pixels of the picture), `n`, then `n` times `bone, x, y, weight` (where it sits on that
  bone; the weights add up to 1). Triangles are three vertex numbers each. `pieces` (optional): `[first triangle, count]`
  per body part, back to front.
- **Clips** (moves): `seconds`, `repeat` (else it plays once, then goes back to what repeats), `stay` (keeps the last pose,
  as "death" always does), `layer` (0 to 3: layers play together, and a higher one wins the bones it moves: wings that
  flap under every other move), and per bone and channel keys `[time, value]`, straight lines in between, or
  `[time, value, "step"]` to jump. Values are where the bone is, not how far it moved. `order`: the pieces back to front
  from that time on (each key names every piece once); before its first key, the order of `pieces`.
- `start`: what plays when it is made and after `R36StopAct`, one move per layer (default "idle").
- Scale 3 by default (1 in pixel-art games), like characters. The picture's empty pixels never hide what is behind them,
  also see-through.

## The editor inside the game

One call opens it over the game, like the on-screen keyboard. It takes the buttons until the player is done:

```c
if (R36ButtonPressed(R36_Y)) R36CharacterEditorOpenWith(hero->character, (R36EditorOptions){.hide = "weapon"});
if (R36CharacterEditorResult() == R36_EDITOR_DONE) {
    char *json = R36CharacterToJson(hero->character);
    R36SaveFile("hero.json", json, (int)strlen(json));   // in the game's saves/ folder, like every save
    free(json);
}
```

Characters the player makes are saved like everything else (`R36SaveFile`: the game's `saves/` folder, which `r36 push`
never deletes; in browsers it is kept in the browser). At the start of the game, add the actor from `assets/` and then load
the saved one, if there is one:

```c
char *json = (char *)R36LoadFile("hero.json", NULL);   // NULL: the player made none yet
if (json) R36CharacterFromJson(hero->character, json);
free(json);
```

## Parts of your game's own

A sword of the story, a hat nobody else has: list them in `assets/characters/parts.txt`, with their PNGs in the same folder
(or folders inside it):

```
[hand]
fathers_sword   swords/fathers   pivot=6,22
moon_shield     moon_shield      pivot=8,8 shield
[helmet]
star_crown      star_crown       pivot=16,16 open
```

```c
R36LoadParts("assets/characters/parts.txt");     // in init, before the characters that wear them
R36Equip(hero->character, "fathers_sword");
```

- A line is a name, a picture (without `.png`) and options. The pictures look **left**; a weapon points up. See-through pixels
  stay so. `pivot=x,y` (pixels from the picture's top left) is the point put on the joint: a weapon's grip, the middle of the
  head, a cape's top. A person is about 28 pixels tall; a sword 7 to 13 wide and 18 to 27 tall.
- Slots: `[eyes] [hair] [beard] [shirt] [pants] [armor] [helmet] [back]` and `[hand]`, for both hands: `shield`, `bow` or `magic`
  (a staff) says how it is held and attacks. Clothes are cut into sleeves and legs, so copy the layout of one of the studio's.
  All the options are explained at the top of `sdk/characters/parts.txt`.
- The names are for ever: saved characters use them. They can't be the names of the studio's parts.
- `labels=a,b` says what kind of thing it is, so the game can hide it or offer it alone in the editor (below).
- `r36 characters` shows them after the studio's, and so does the editor inside the game. `R36RandomCharacter` never picks them.
- Their names in another language go in a file beside it, `parts.es.txt`: lines like `fathers_sword = Espada de papá`.

## What the editor offers: labels, locks and language

Every part has **labels** that say what kind of thing it is, and may have several: `weapon blade axe mace spear bow magic
shield quiver cape horn armor hat creature`, and its slot's name (`hair`, `shirt`, `back`...). The pages have labels too: their
slot's name, `skin` and `name`. `R36PartHasLabel("quiver", "weapon")` asks; a game's own parts get theirs with `labels=`.

```c
R36SetLanguage("es");                                      // once, in init: the editor in Spanish
R36CharacterEditorOpenWith(&hero, (R36EditorOptions){
    .hide = "weapon armor body mount",                     // none of these, wherever they are (the quivers among the capes too)
    .owned = owned});                                      // "red_cape tiara hair_3 ...": the parts the player has
```

- `hide`: labels the game does not offer. `show`: only these (`"hair shirt pants skin name"`). A page with nothing left is
  not there. What the character already wears stays on, also when it is hidden.
- `owned`: the part names the player has, with spaces between (build the text from the game's save). The others show a
  **lock**: the player can try them on, and they come off when the player finishes. What the character wears when the
  editor opens counts as the player's. Without `owned`, nothing is locked. Buying is the game's own screen.
- `R36SetLanguage` changes the editor's texts and the names of the studio's parts. The languages are files in
  `sdk/locales/` (Spanish so far: `es`); a new one is a copy of `es.txt`, a line in `sdk/cmake/r36.cmake` and one in
  `sdk/src/locale.c`.
- The older flags (`R36_EDITOR_NO_WEAPONS`...) still work and are going away: each hides its pages.

## Adding parts to the studio

The art is in `sdk/characters/art/`, listed in `sdk/characters/parts.txt` (the format is explained there). Put the PNG in,
add its line, run `sdk/tools/make_characters.py` and check it in the editor. Never rename a part: saved characters use the names.
Options in `parts.txt` say how a part is worn: `open` (a crown: the hair stays), `behind=` (what falls behind the shoulders: long
hair, a veil), `skirt=` (with `[pants]`: a skirt over the legs) and `collar=` (with `[back]`: fur or a mantle over the shoulders).
The parts in `art/drawn/` are drawn by `sdk/tools/draw_parts.py`: change their shapes and colours there.

A new body (`[body]`) is a 32x32 picture with the head, body, arms and feet where `art/spum/Human_1.png` has them, looking
left, in its own colours. The head may use the free columns on its right (ears).
