// Hill Hopper's rules: what things are and what happens to them. No drawing or sounds here (src/looks.cpp
// does those, reacting to the events below), so the tests in tests/ run all of it without a window.
#pragma once

#include "r36_ecs.hpp"

namespace hopper {

// Kinds of things (tags), set by the prefabs of the same name in Tiled's object classes.
struct Player {};
struct Coin {};
struct Slime {};
struct Goal {};

// A walker that turns around at walls. Tiled: property "Patrol.speed" on a slime.
struct Patrol {
    float speed = 100;
    float dir = -1;   // -1 left, 1 right
};

// States
struct Dead {};       // the hero lost: it jumps up and falls off the screen
struct Squashed {};   // a stomped slime (removed by its Lifetime)

// The game (a singleton).
struct Level {
    R36Tilemap *map = nullptr;          // (r36 handles: the 2D layer owns them)
    R36TileLayer *decor = nullptr;      // where the spikes are
    int score = 0;
    int coinsLeft = 0;
    bool won = false;
    bool lost = false;
};

// The tuning, in one place.
constexpr float kGravity = 1800;
constexpr float kRunAccel = 2400, kRunSpeed = 320, kRunDrag = 1800;
constexpr float kJumpSpeed = 660, kShortHopSpeed = 240, kFallLimit = 1000;
constexpr float kStompBounce = 560, kDeathJump = 700;
constexpr int kSpikeTile = 7;
constexpr int kCoinPoints = 10, kStompPoints = 50;

// Events (r36::Events<T> buffers) for the looks and sounds.
struct Jumped { float x, y; };
struct CoinTaken { float x, y; };
struct Stomped { float x, y; };
struct Died { int unused = 0; };
struct Won { int score = 0; };

// The rules: components, prefabs and systems. world.import<r36::sim>() first.
struct rules {
    explicit rules(flecs::world &world);
};

// Loads a level: its tile layers, and its objects from prefabs. False if the map does not load.
bool StartLevel(flecs::world &world, const char *path);

}  // namespace hopper
