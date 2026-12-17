// The rules of Crate Tumble: what happens. No drawing or sounds here: the tests (tests/) run these without a
// window. Physics: Box2D through r36_box2d.hpp (r36 docs box2d). Follow the Flecs guide (r36 docs flecs).
#pragma once
#include "r36_box2d.hpp"

namespace crates {

// Tags and components
struct Crate {
    bool hit = false;                 // a ball has touched it
};
struct Ball {};
struct Cannon {
    float aim = -35;                  // degrees: 0 points right, -90 straight up
    float power = 0;                  // 0..1 while A is held
    bool charging = false;
};

// The level (a singleton).
struct Level {
    int crates = 0;                   // crates at the start
    int knocked = 0;                  // crates knocked off the cliff
    int shots = 0;
    bool won = false;
};

// The tuning, in one place.
constexpr float kGravity = 600;       // pixels/s²
constexpr float kAimSpeed = 60;       // degrees per second
constexpr float kAimHighest = -80, kAimLowest = -5;
constexpr float kChargeTime = 1.2f;   // seconds of A for a full-power shot
constexpr float kSlowestShot = 450, kFastestShot = 1300;   // pixels per second
constexpr float kBallSize = 28;       // pixels across
constexpr float kBallDensity = 6;     // heavier than a crate (1): it knocks them over
constexpr float kCrateSize = 48;
constexpr float kMuzzle = 44;         // the ball leaves the cannon this far from its centre
constexpr float kGone = R36_SCREEN_HEIGHT + 120;   // below this, crates and balls have fallen off the world

// Events (r36::Events<T> buffers) for the looks and sounds.
struct Fired { float x, y; };
struct CrateDown { float x; };
struct TowerDown {};

// The rules: components, prefabs and systems.
struct rules {
    explicit rules(flecs::world &world);
};

// Loads the level (a Tiled map: the ground and cliff tiles, the cannon and the crates as objects).
bool StartLevel(flecs::world &world, const char *path = "assets/level.tmj");

// Where a shot of the cannon leaves it, and how fast (pixels/s): for the looks and the tests.
Vector2 Muzzle(const r36::Position &p, const Cannon &c);
Vector2 ShotVelocity(const Cannon &c);

}  // namespace crates
