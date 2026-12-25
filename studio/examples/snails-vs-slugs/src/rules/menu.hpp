// The title menu's rules: which items it has, moving through it and through the grid of levels, and which levels are
// unlocked (every level up to the furthest one reached; they can be played again). The title scene in main.cpp draws
// them and saves the numbers ("level": the one to go on from; "unlocked": the furthest one reached).
#pragma once

#include <vector>

namespace snails::menu {

enum class Item { Continue, NewGame, ChooseLevel, ResetProgress, Exit };

// Continue only once a game has gone past level 1; Reset progress only once there is some; Exit only where the game
// can quit (not in a browser).
std::vector<Item> Items(int savedLevel, int unlocked, bool canQuit);

// Up and down through the menu, wrapping round.
int Step(int selected, int count, int step);

// The grid of levels, numbered from 1. Moves stop at the edges and never leave the levels there are; a move onto a
// locked level is allowed (it shows as locked and cannot be started).
constexpr int kGridColumns = 5;
int GridMove(int level, int dx, int dy, int levels, int columns = kGridColumns);

bool Unlocked(int level, int unlocked);             // level 1 always
int NextLevel(int won, int levels);                 // the level after the one just won (after the last: 1)
int Reached(int unlocked, int won, int levels);     // the furthest level once `won` is won (never goes back)

}  // namespace snails::menu
