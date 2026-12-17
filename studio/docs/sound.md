# Sound effects: recipes in one style

A game's sound effects are recipes in `assets/sounds.ini`, made into sounds by the game when it starts (no sound
files). The game plays one with `R36PlaySound("jump")`. You cannot hear, so you work in two ways: the kid listens
and tells you what to change, and `r36 sound show` draws a sound so you can check what you made.

```
r36 sound new                   start assets/sounds.ini from the arcade palette (r36 sound palettes lists them)
r36 sound play jump coin        play sounds on the laptop's speakers, one after the other, numbered
r36 sound play --console jump   ...on the console's speaker (anything made with r36 must be running there)
r36 sound play --all            the whole pack, to hear whether it fits together
r36 sound board [--console]     the sound board: the kid browses and replays the sounds, and picks options
r36 sound picks [--console]     what the kid picked on the board (sound = option)
r36 sound show jump             a picture: waveform on top, pitch over time below; plus a description in words
r36 sound check                 errors with line numbers, warnings (too loud, silent), every sound's length
r36 sound reload [--sim]        the running game reloads the file: try sounds in the game without rebuilding
```

## The file

```ini
[palette]                 # the pack's style: every sound starts from it
name = arcade
wave = square
duty = 0.25
lowpass = 6500
release = 0.18
volume = 0.45
echo = 0.07

[jump]                    # a sound: R36PlaySound("jump")
about = a springy jump    # for people; ignored
note = C4
to = +12                  # slides an octave up
release = 0.16
```

`#` starts a comment (at the start of a line or after a space; `F#4` is a note). Names use letters, digits, `_`,
`-` and `.`.

**The palette is the style.** Sounds should change mostly their notes, slides and lengths, and keep the palette's
wave, filter, echo and loudness: that is what makes a pack sound like one game. To change the style of the whole
pack (softer, crunchier, more echo), change the palette. Pick notes from one scale (the arcade palette uses C major
pentatonic: C D E G A) so sounds that play together do not clash.

## Keys

| Key | Meaning | Default |
|---|---|---|
| `wave` | `square` (a pulse, see `duty`), `triangle` (soft, flute-like), `sine` (pure, round), `saw` (buzzy, brassy), `noise` (hiss, crashes; `note` makes it deeper or hissier) | square |
| `duty` | the pulse's width, 0.05 to 0.95: 0.5 hollow, 0.25 nasal, 0.125 thin | 0.5 |
| `note` | the pitch: a note (`C5`, `F#4`, `Bb3`) or Hz (`440`) | C5 |
| `to` | slides to this pitch over the sound: a note, Hz, semitones from `note` (`+12` is an octave up, `-7`) or `none` | none |
| `arp` | a run of notes, in semitones from `note` (`0 4 7 12` is a major chord, up); it stays on the last | none |
| `arp_step` | seconds per `arp` note | 0.07 |
| `vibrato`, `vibrato_rate` | wobble: semitones, and times per second (fast and small is a trill, slow and big is sad) | 0, 6 |
| `noise` | mixes hiss into a tone, 0 to 1 (hits, crunch) | 0 |
| `attack` | seconds to get loud (0.002 a click, 0.1 a swell) | 0.005 |
| `hold` | seconds at full loudness | 0.05 |
| `release` | seconds to fade out | 0.2 |
| `punch` | extra loudness right at the start, 0 to 2 (impacts) | 0 |
| `volume` | 0 to 2; keep peaks below 1 (`r36 sound check` warns) | 0.5 |
| `lowpass`, `lowpass_to` | removes the top above this Hz (lower is muffled), and sweeps to `lowpass_to`; 0 is off | 0 |
| `resonance` | 0 to 0.95: a peak at the `lowpass` frequency (wah, zap) | 0 |
| `highpass` | removes the bottom below this Hz (thin, tinny) | 0 |
| `bits`, `crush` | lo-fi: fewer bits (8, 4) and fewer samples per second (8000) | off |
| `echo`, `echo_mix` | an echo every `echo` seconds, each `echo_mix` as loud (room, cave, space) | 0, 0.35 |
| `repeat`, `repeat_every`, `repeat_volume` | plays it again: how many times, how far apart, each how loud (rattles, bubbles) | 1, 0.1, 0.7 |
| `delay` | seconds of silence first (to time a `layer`) | 0 |
| `layer` | other sounds played with this one, e.g. `layer = thud` (up to 4) | none |
| `vary` | each play goes up to this many semitones up or down, so repeats do not sound robotic (0 for music and menus) | 0 |

A sound lasts `delay + attack + hold + release`, plus repeats, echoes and layers (at most 5 s).

## In the game

```c
R36PlaySound("coin");
R36PlaySoundPitch("coin", 1.0f + combo * 0.06f);   // higher for each coin in a row
if (R36HasSound("splash")) ...
R36LoadSounds("assets/other.ini");                 // another file (assets/sounds.ini loads by itself)
```

An unknown name is written to the game's log once (`r36 logs`); errors in the file are written to the log when the
game starts, and the game keeps the sounds it had. In a Flecs game, play sounds where the game reacts to events
(the looks module, observers of `Crash`, `Jumped`, ...), not in the rules.

## The sound board

`r36 sound board` opens a small app in the simulator (`--console`: on the console) with one row per sound. Options
named `name.1`, `name.2`, `name.3` share a row as numbered buttons; sounds that are only used as a `layer` of
others are not shown. The kid presses up/down to choose a sound, left/right to switch option (it plays), A to play
it again, X to play all its options in turn, and Y to pick the one they like. The board shows the sound's `about`,
its length, its loudness and its waveform, and reloads the file whenever it changes, so you can edit an option while
the kid listens. `r36 sound picks` prints what they picked, e.g. `fire = fire.2`. (On the console, send your edits
with `r36 sound reload`.)

## Finding the right sound with the kid

Kids say what they hear ("more boing", "too scary", "like a coin in Mario but softer"); turn that into recipe
changes, one or two keys at a time:

1. **List the moments** that need a sound (jump, coin, hit, win...), and agree on the style first: play the pack
   with `r36 sound play --all` and ask whether it feels like their game. Change the palette until it does.
2. **For each moment, offer three to try**, named `jump.1`, `jump.2`, `jump.3`, clearly different (a different
   wave, slide or length, not tiny changes), with an `about` that says how each differs. Open the sound board
   (`r36 sound board`) and let the kid listen and pick; read the picks with `r36 sound picks`. Or play a few in
   the terminal: `r36 sound play jump.1 jump.2 jump.3`. Ask what to change ("number 2 but faster").
3. **Change and play again** until they say yes. Check your work with `r36 sound show` (is it as long as you
   meant, does the pitch go where you meant, is it too loud?).
4. **Adopt it:** rename the winner to the name the game plays (`[jump]`), delete the others, `r36 sound check`.
5. **Hear it in the game:** `r36 sound reload --sim` (or `r36 sound reload` on the console) while the game runs,
   then let them play. Some sounds only feel right in the game.

Typical shapes: a jump slides up (`to = +12`); a landing or thud is short, low and punchy (`wave = sine`, low `note`,
`punch`); a coin is two quick high notes (`arp = 0 5`); a hit mixes in noise (`noise = 0.5`); an explosion is noise
sliding down with a closing `lowpass`; a power-up climbs an `arp`; winning is a happy `arp` with a `layer` of bass;
losing slides slowly down with `vibrato`.
