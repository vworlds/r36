# R36

Turning an R36 handheld game console into a console that kids make their own games for, together with a coding
agent (Claude Code, OpenCode).

- The console boots a small Linux system into a menu of the games made for it.
- On the laptop, the agent writes the game in C or C++ (raylib plus a small `r36` library), plays it in a window
  that looks like the console, and checks it with screenshots and simulated button presses.
- One command sends the game to the console; the same game also runs in web browsers and on phones.

| Folder | What |
|---|---|
| [studio/](studio/) | **R36 Studio**: the game library (SDK), the console's game menu, the `r36` command, the game template and guides. Start with [studio/README.md](studio/README.md) |
| [linux/](linux/) | The console's Linux image, made from the R36's original card: [linux/README.md](linux/README.md) |
| [spikes/](spikes/) | Experiments that chose the stack (LÖVE, web runtimes, native 3D, raylib) and their measurements: [spikes/SPIKES.md](spikes/SPIKES.md) |

Quick start, with a console that already runs the image:

```
studio/tools/r36 setup                    # r36 on the PATH, Docker images
r36 console-install && r36 console-start  # the game menu on the console
r36 new ~/games/my-game "My Game"         # a new game; then run your agent in that folder
```
