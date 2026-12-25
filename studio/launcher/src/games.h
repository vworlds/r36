// games.h - finding the games on the console: folders with a game.toml and the program it names.
#ifndef LAUNCHER_GAMES_H
#define LAUNCHER_GAMES_H

#include "r36.h"

#define MAX_GAMES 128

typedef struct GameInfo {
    char id[64];            // folder name
    char dir[512];          // full path of the folder
    char title[96];
    char author[96];
    char description[400];
    char exec[64];
    Texture2D icon;         // id 0 when the game has no icon.png
    Color color;            // for the drawn icon
    bool last;              // `last = true`: always at the end of the list (the Options app)
} GameInfo;

// Reads every game folder in `gamesDir` into `games`, sorted by title. Returns how many were found.
int LoadGames(const char *gamesDir, GameInfo *games, int max);
// Puts the games in the order of a text file: one game id (its folder name) per line, # starts a comment. Games it does
// not name come after those, keeping their order. No file: nothing changes.
void OrderGames(GameInfo *games, int count, const char *path);
void MoveLastToEnd(GameInfo *games, int count);   // `last = true` entries go to the end, keeping their order
void UnloadGames(GameInfo *games, int count);

// Finds a game by id. Returns its index or -1.
int FindGame(const GameInfo *games, int count, const char *id);

#endif
