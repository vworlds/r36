# Where the characters come from

- **Skeleton, animations, body and the first weapons** (`rig.json`, `art/spum/`): SPUM, Soonsoon Pixel Unit Maker 1.0.2
  (free version), copyright 2021 Soonsoon, https://github.com/soonsoon2/SPUM. Its README gives the licence as MIT.
- **The other parts** (`art/`): the parts collection put together by the studio's author, in SPUM's layout.
- **The creatures' bodies** (`art/body/`: skeleton, zombie, goblin, orc, gnoll): drawn for the studio, in the layout of
  SPUM's human (whose body and limbs all but the skeleton recolour).
- **Hair 43 and 44** (`art/hair/Hair_43.png`, `Hair_44.png`): drawn for the studio after Hair 38.
- **Long hair, bodices, skirts, crowns, headscarves and long capes** (`art/drawn/`): drawn for the studio by
  `../tools/draw_parts.py`, which makes them again.
- **The horses' skeleton and gallop** (`../tools/make_characters.py`) and the animations in `animations.json`: written for
  the studio.

`parts.txt` lists the parts with the names games use. `../tools/make_characters.py` packs everything into `parts.png` and
`../src/character_data.h`, which are embedded in the games that use characters.
