// The rules of the game: what happens. No drawing or sounds here: the tests (tests/) run these without a window.
// Follow the Flecs guide (r36 docs flecs) and r36 docs ecs.
#pragma once
#include "r36_ecs.hpp"

namespace game {

// Tags and components
struct Player {};
struct Star {};

// The game (a singleton).
struct Score {
    int points = 0;
};

// The tuning, in one place.
constexpr float kSpeed = 220;      // how fast the blob moves (pixels per second)
constexpr int kStarPoints = 1;     // points for a star
constexpr int kStars = 5;          // stars on the screen at once

// Events (r36::Events<T> buffers) for the looks and sounds.
struct StarTaken { float x, y; };

// The rules: components, prefabs and systems.
struct rules {
    explicit rules(flecs::world &world);
};

// Puts the player and the first stars in the world.
void StartGame(flecs::world &world);

}  // namespace game
