# R36 repository

Three parts, each with its own guide. Read the one for the part you are working on:

- `studio/`: R36 Studio (the r36 game SDK on raylib, the launcher, the `r36` CLI, templates, docs).
  Read `studio/AGENTS.md`. Agents making or porting a game read `r36 docs` instead.
- `linux/`: the console's Linux image (`prepare.sh`, `stage.sh`). Read `linux/README.md`. The vendor files and
  build trees (`linux/build`, `linux/out`) are not in git; never add them.
- `spikes/`: past experiments and their results (`spikes/SPIKES.md`). Read-only history; only small sources are
  kept in git (see `spikes/.gitignore`).

Shared devices (a convention of this development laptop, not part of the product: kids make one game at a time):
while several agent sessions seed the studio with examples and ports, they share one laptop simulator and one R36
console. Take turns with `lease` (`tools/lease`, on the PATH): `lease take sim --as "<your session name>" --note "what for"` before
using the simulator (`console` for the console), `lease renew` while you work, `lease release` when done, and
`lease wait` instead of asking other sessions. `lease status` shows who holds what; `lease --help` for the rest.
Leases expire by themselves (15 minutes by default), so renew them. Do not message other sessions to book a device.

Rules for the whole repository:

- Agent instructions live in AGENTS.md files only (no tool-specific files), so Claude Code and OpenCode both work.
- The repository is public: never commit passwords, password hashes, private keys, the vendor's EmuELEC files
  or personal details. The console's sudo password and the image's `DEV_HASH` stay outside the repository.
- Games made with the studio live in their own repositories, not here (only the demo and examples are here).
