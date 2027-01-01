# Getting started with R36 Studio

R36 Studio makes games for the **R36 handheld** with a coding agent (Claude Code, OpenCode or similar). One C or
C++ source builds for three places:

- the **laptop**: a window that looks like the console, played with the keyboard;
- the **R36**: the handheld itself (aarch64 Linux, 1024x768, gamepad only);
- **web browsers**, on computers and phones.

Games use **raylib 6.2** (https://www.raylib.com/cheatsheet/cheatsheet.html) plus the **r36 library** (`r36 docs
api`). The `r36` command builds everything in Docker, runs the game, sends it to the console and debugs it there.

There are three guides:

| Guide | When |
|---|---|
| This file (`r36 docs start`) | Setting up a laptop and a console, and making a new game from scratch |
| `r36 docs game` | Making and testing a game day to day (the `AGENTS.md` every game gets) |
| `r36 docs 2d` | The 2D layer (like Phaser): sprites, animations, Tiled maps, camera, physics, tweens |
| `r36 docs porting` | Porting an existing game (e.g. TypeScript) to the stack |
| `r36 docs ecs` | Games as Flecs worlds (C++): rules as systems with tests, r36's physics and drawing modules |
| `r36 docs flecs` | The Flecs guide: the rules and patterns every Flecs game follows |
| `r36 docs box2d` | Box2D physics for Flecs games (things that tumble, stack, roll), Tiled collision shapes |

## 1. Set up the laptop (once)

Needs Linux (x86_64), Docker (usable without sudo), git and ssh. Then:

```
cd <the studio folder>                           # e.g. ~/src/r36/studio
tools/r36 setup                                  # puts `r36` on the PATH (~/.local/bin) and builds the Docker images
r36 docs                                         # check: prints where the studio is and the guides
```

The images are `r36-sdk:1` (laptop and console compilers, Debian 12 to match the console's glibc 2.36) and
`r36-sdk-web:1` (Emscripten 7.0.5). The first build of each game compiles raylib too and takes a minute; later
builds are quick.

## 2. Set up the console (once)

The console runs a small Linux system, built from `../linux` (`stage.sh` makes the SD card image). Until the R36
software is part of that image, install it over SSH:

1. Put the console on the Wi-Fi and find its address (the launcher also shows it at the bottom of its screen).
2. Make sure `ssh dev@<address>` works **without a password** (copy your key: `ssh-copy-id dev@<address>`).
   The `r36` command talks to `dev@r36-dev.local` unless you set `R36_HOST=dev@<address>` in your shell profile.
3. Consoles flashed with a current image (`../linux`) boot into the game launcher already. On an older one,
   run `r36 console-setup` once (it asks for the console's sudo password): the launcher then starts at boot,
   gets a Terminal entry, and `/storage` becomes writable by `dev`.
4. Install the newest launcher and session scripts from this studio:
   ```
   r36 console-install   # builds the launcher and the volume-key service, copies them, restarts the launcher
   r36 status            # check: "running: launcher or nothing"
   ```
   `r36 console-stop` pauses the launcher so programs run over SSH can use the screen; `r36 console-start`,
   `r36 push` or a reboot bring it back. The launcher's **Terminal** entry opens the text console, logged in as
   `dev`; typing `exit` returns to the launcher.

The launcher lists the games by title. For an order of your own, write their folder names, one per line, in
`/storage/r36/order.txt` on the console; games it does not name come after those.

What runs where on the console: games in `/storage/games/<id>`, the launcher and scripts in `/storage/r36`,
logs, screenshots and status files in `/tmp/r36`. `/storage` is the only place that is writable and survives a
reboot.

## 3. Make a new game from scratch

```
r36 new ~/games/bat-attack "Bat Attack"          # C; add --cpp for C++
cd ~/games/bat-attack
```

This copies the template: a tiny working game (a blob you move with the d-pad) and a git repository.

```
bat-attack/
  game.toml        title, author, description, version: shown in the console's menu (keep exec and icon)
  icon.png         optional, 256x256: the menu's icon (otherwise a coloured letter)
  CMakeLists.txt   r36_game(SOURCES src/main.c ...): add new source files here
  src/main.c       the game
  assets/          images, sounds, fonts, models: loaded with "assets/..." paths
  AGENTS.md        instructions for the coding agent (Claude Code and OpenCode both read it)
```

Then start the agent **in the game folder** (`claude` or `opencode`) and describe the game. The game's
`AGENTS.md` tells it how to write the code, test it, take screenshots, commit each step and send the game to the
console. To work by hand instead:

```
r36 run             # build and play on the laptop (keyboard: arrows, Z = A, X = B, A = X, S = Y, Q/W = L1/R1,
                    # 1/2 = L2/R2, Enter = START, Backspace = SELECT, IJKL = right stick, F12 = screenshot)
                    # The window opens where it was when the game last quit normally (kept in
                    # ~/.config/r36/window), unless that place is on no connected monitor.
r36 push            # build for the console, copy it there and start it; it stays in the console's menu
r36 web             # build for browsers and serve it on the network (open the address on a phone; add ?noskin
                    # for the game alone, ?fps for a frame counter). A phone held upright gets the picture on top
                    # and, below it, a joystick (also the d-pad), A B X Y, SELECT and START; held sideways, the
                    # drawn console. ?phone shows the phone's page on a laptop, ?console the console on a phone
```

### The shape of a game

```c
#include "r36.h"

static Vector2 pos = {512, 384};

static void Init(void) { /* load textures, sounds, fonts from assets/ */ }

static void Update(float dt) {                       // dt = seconds since the last frame
    pos = Vector2Add(pos, Vector2Scale(R36Stick(0), 300 * dt));
    if (R36ButtonPressed(R36_A)) R36PlaySfx(R36_SFX_JUMP);
}

static void Draw(void) {                             // the screen is 1024x768, (0,0) is the top left
    ClearBackground(DARKBLUE);
    DrawCircleV(pos, 40, YELLOW);
}

int main(void) {
    return R36Run((R36Game){.title = "Hello", .init = Init, .update = Update, .draw = Draw});
}
```

- r36 runs the frames: never write your own loop (the browser needs it this way).
- Read input only through r36 (no keyboard or mouse on the console). Buttons are the console's: `R36_UP DOWN LEFT RIGHT A B X Y L1 R1 L2 R2 SELECT START L3 R3`. Holding START +
  SELECT for a second always goes back to the console's menu.
- Everything in raylib works for drawing, text, textures, sound and 3D. The r36 extras: `R36PlaySfx` (sounds
  without files), `R36Vibrate` (the console's vibration motor), `R36SetPower` (how fast the console's CPU runs), `R36FlashStickLights`/`R36StickLightEffect` (the light rings around the sticks), `R36SaveJson`/`R36LoadJson` (high scores and progress, in the game's `saves/` folder; `R36SaveFile` for other files), `R36Batch` (fast 3D), a smaller canvas for heavy
  games (`.width = 640, .height = 480`), `.pixelArt = true`, and `drawHud` for sharp text on top.
- JSON: cJSON comes with the studio (`#include "cJSON.h"`), for games that read or write their own data files.
- 2D games: the 2D layer (`r36 docs 2d`) works like Phaser (scenes, sprites, Tiled maps, camera, physics).
- Games that will grow: `r36 new <folder> --ecs` starts a Flecs game (rules, looks and tests apart); read
  `r36 docs ecs` and follow the Flecs guide (`r36 docs flecs`).
- See `r36 docs api` for everything, and the example games (`r36 examples` downloads them to the studio): `examples/hill-hopper` (the 2D layer and Flecs), `examples/snails-vs-slugs` (Box2D physics),
  `examples/star-catcher` (a complete 2D game in plain raylib),
  `examples/football-3d` (3D with batches), `examples/button-test` (all the inputs).

### Debugging (also on the console)

Add `--sim` to talk to the game running on the laptop; without it, they talk to the console.
Several can run at once on the laptop when each has a name: `r36 run --bg --sim=left`, `r36 shot --sim=left`. `r36 sims`
lists them. Each opens where you last moved it, or beside the others, and never takes the keyboard from what you are typing.

On a computer without a screen (a server you reach over SSH), `r36 screen start` makes a virtual one, once: simulators
then open on it by themselves and `r36 shot --sim` works as on a laptop. To watch them, run `r36 screen view <that
computer>` on the computer you sit at: a browser page shows the screen, and its windows can be moved and played.

```
r36 run --bg                       # start the game on the laptop in the background (silent; --sound to hear it), wait until it runs
r36 status [--sim]                 # what runs, frames per second
r36 shot [--sim] shot.png          # screenshot
r36 press [--sim] a 0.2 right 1    # press buttons
r36 input [--sim] "hold right 1" "wait 0.5" "press start+select 1.2" "stick right 1 0 0.5"
                                   # both return when the game has played the input (--nowait: at once)
r36 logs [--sim]                   # output, R36Log lines and crash backtraces
r36 stop [--sim]                   # stop the game (the console goes back to its menu)
r36 list / r36 remove <id>         # games on the console
r36 addr2line <desktop|r36>        # the last crash as function names and lines (same build that crashed)
```

## 4. Where to go next

- Working on the studio itself (the SDK, launcher, CLI): read `AGENTS.md` at the root of the studio.
- The design decisions and performance measurements behind the stack: `../spikes/SPIKES.md`.
