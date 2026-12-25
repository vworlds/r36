#include "menu.hpp"

#include <algorithm>

namespace snails::menu {

std::vector<Item> Items(int savedLevel, int unlocked, bool canQuit) {
    std::vector<Item> items;
    if (savedLevel > 1) items.push_back(Item::Continue);
    items.push_back(Item::NewGame);
    items.push_back(Item::ChooseLevel);
    if (unlocked > 1 || savedLevel > 1) items.push_back(Item::ResetProgress);
    if (canQuit) items.push_back(Item::Exit);
    return items;
}

int Step(int selected, int count, int step) { return count > 0 ? ((selected + step) % count + count) % count : 0; }

int GridMove(int level, int dx, int dy, int levels, int columns) {
    const int index = level - 1, col = index % columns, row = index / columns, lastRow = (levels - 1) / columns;
    const int c = std::clamp(col + dx, 0, columns - 1), r = std::clamp(row + dy, 0, lastRow);
    return std::min(r * columns + c, levels - 1) + 1;   // (a short last row: its last level)
}

bool Unlocked(int level, int unlocked) { return level == 1 || level <= unlocked; }

int NextLevel(int won, int levels) { return won < levels ? won + 1 : 1; }

int Reached(int unlocked, int won, int levels) { return std::max(unlocked, std::min(won + 1, levels)); }

}  // namespace snails::menu
