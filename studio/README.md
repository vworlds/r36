# R36 Studio

Make games for the R36 handheld with a coding agent (Claude Code or OpenCode). Play them on the laptop in a
window that looks like the console, send them to the console, and share them as web pages. Games are C or C++ on
raylib 6.2 plus the `r36` library, and one source builds for all three.

**Start here:**

| I want to... | Read |
|---|---|
| Set up a laptop and a console, or make a new game from scratch | [docs/getting-started.md](docs/getting-started.md) (`r36 docs start`) |
| Make and test a game day to day | [template/AGENTS.md](template/AGENTS.md) (`r36 docs game`), copied into every new game |
| Port an existing game (e.g. TypeScript) | [docs/porting.md](docs/porting.md) (`r36 docs porting`) |
| Look up the API | [sdk/include/r36.h](sdk/include/r36.h) (`r36 docs api`) and the raylib cheatsheet |
| Make a 2D game (Phaser-like sprites, maps, physics) | [docs/2d.md](docs/2d.md) and [sdk/include/r36_2d.h](sdk/include/r36_2d.h) (`r36 docs 2d`) |
| Work on the studio itself | [AGENTS.md](AGENTS.md) |

In short:

```
tools/r36 setup                                # once: r36 on the PATH, Docker images
r36 new ~/games/bat-attack "Bat Attack"        # a new game (add --cpp for C++)
cd ~/games/bat-attack
r36 run                                        # play it on the laptop
r36 push                                       # send it to the console and play it there
r36 web                                        # play it in a browser or on a phone
```
