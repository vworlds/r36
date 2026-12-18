// The rules of Snails Vs Slugs: what happens. No drawing or sounds here: the tests (tests/) run these without a
// window. Physics: Box2D through r36_box2d.hpp (r36 docs box2d). Follow the Flecs guide (r36 docs flecs).
//
// Slugs hide in buildings of wood, stone and crates. The player has a few cannon balls per level: knock the
// buildings down so their pieces fall on the slugs. Every hard hit (a ball, a falling piece, or the slug's own
// fall) knocks off one piece of a slug's armor; a slug with no armor left is squashed by the next one. The level
// is won when every slug is squashed. Levels: assets/levels/NN.tmj.
// Pieces: wood, crates and glass break when hit harder than their strength; stone never does. TNT explodes when
// knocked hard: the blast throws things, breaks pieces, hits slugs and lights other TNT (chain reactions).
#pragma once
#include <string>

#include "r36_box2d.hpp"

namespace snails {

// Components
struct Cannon {
    float elevation = 35;             // degrees above the ground
    int facing = 1;                   // 1: shoots to the right, -1: to the left (Tiled: Cannon.facing)
    float power = 0;                  // 0..1 while A is held
    bool charging = false;
    bool waitForRelease = true;       // ignore A until it is let go: at the start of a level (A may still be held
                                      // from "next level") and after a press that only brought the cannon into view
};
struct Ball {
    float still = 0;                  // seconds it has hardly moved (then it goes)
};
struct Slug {
    int armor = 0;                    // pieces of armor: 0 plain, 1 a helmet, 2 a helmet and a shield
    float safe = 0;                   // seconds it cannot lose another piece (one crash is one hit)
    bool smashed = false;             // hit with no armor left: squashed at the end of the step
};
struct Squashed {};                   // a slug that lost: it shows squashed a moment, then goes
enum class PieceKind : uint8_t { Wood, Stone, Crate, Glass, Tnt };
struct Piece {                        // a piece of a building
    PieceKind material = PieceKind::Wood;
};
struct Breakable {
    float strength = 600;             // a hit faster than this (pixels/s) breaks it
    bool broken = false;              // broken this step: it goes at the end of the step
};
struct Explosive {
    float fuse = -1;                  // seconds until it explodes once lit (-1: not lit)
};

// The level (a singleton).
struct Level {
    int number = 1;
    std::string title;
    int balls = 4;                    // cannon balls the level gives
    int shots = 0;
    int slugs = 0;                   // slugs at the start
    int squashed = 0;
    float width = R36_SCREEN_WIDTH, height = R36_SCREEN_HEIGHT;   // the map, in pixels
    float waiting = 0;                // seconds since the last ball stopped, with no balls left
    bool won = false, lost = false;
    // Judging the last shot: did it hurt any slug? (A miss makes slugs laugh: the Taunt event.)
    int judgedShots = 0;              // shots judged (or being judged)
    int progressAtShot = 0;           // Progress() when that shot was fired
    bool judging = false;
    float judgeWait = 0;              // seconds since its ball was gone
    int BallsLeft() const { return balls - shots; }
};

// The tuning, in one place.
constexpr float kGravity = 600;       // pixels/s²
constexpr float kAimSpeed = 50;       // degrees per second
constexpr float kAimLowest = 5, kAimHighest = 85;
constexpr float kChargeTime = 1.2f;   // seconds of A for a full-power shot
constexpr float kSlowestShot = 450, kFastestShot = 1300;   // pixels per second
constexpr float kBallSize = 28;       // pixels across
constexpr float kBallDensity = 12;    // much heavier than wood (0.6): it knocks buildings over
constexpr float kMuzzle = 44;         // the ball leaves the cannon this far from its centre
constexpr float kHurtSpeed = 140;     // hits slower than this (pixels/s) do not hurt a slug
constexpr float kCrushMass = 4;       // kilograms: a piece this heavy resting on a plain slug crushes it (a stone
                                      // block is 5.6; a crate 2.3, a plank 1.4)
constexpr float kThroughSpeed = 300;  // a ball landing on a piece this fast also hits the slugs under it
constexpr float kArmorSafe = 1.0f;    // seconds after losing a piece of armor before it can lose another
constexpr float kSquashTime = 0.8f;   // seconds a squashed slug stays
constexpr float kBallRests = 1.0f;    // a ball that hardly moves this long goes
constexpr float kBallRolling = 2.5f;  // a ball rolling on something slows down this fast (1/s)
constexpr float kSettleTime = 3.0f;   // seconds to wait after the last ball, before the level is lost
constexpr float kTauntWait = 0.6f;    // seconds after a shot's ball is gone before the slugs judge it
constexpr float kMargin = 150;        // things this far outside the map have fallen off the world
// Breaking and exploding.
constexpr float kGlassStrength = 180;   // glass breaks from a short fall
constexpr float kCrateStrength = 450;
constexpr float kWoodStrength = 650;    // planks break from a cannon ball or a big crash
constexpr float kTntTrigger = 260;      // a hit faster than this sets TNT off
constexpr float kBlastRadius = 170;     // pixels around an explosion that it reaches
constexpr float kBlastSpeed = 750;      // how hard it throws things at its centre (pixels/s, less further away)
constexpr float kChainDelay = 0.15f;    // seconds before TNT lit by another explosion goes off

// Events (r36::Events<T> buffers) for the looks and sounds.
struct Fired { float x, y; };
struct ArmorLost { float x, y; int piece; };   // piece: 1 the helmet, 2 the shield (it flies off)
struct SlugSquashed { float x, y; };
struct Crash { float x, y, speed; };  // a piece hit something hard
struct PieceBroken { float x, y, w, h, angle; PieceKind material; };
struct Exploded { float x, y; };
struct LevelWon {};
struct LevelLost {};                  // (out of balls: every slug left laughs at the player)
struct Taunt {};                      // a shot hurt no slug: some of the slugs laugh at the player

// The rules: components, prefabs and systems.
struct rules {
    explicit rules(flecs::world &world);
};

// Loads level `number` (assets/levels/NN.tmj). False when there is no such level.
bool StartLevel(flecs::world &world, int number);
bool LevelExists(int number);

// Where a shot of the cannon leaves it, its direction (degrees on the screen) and speed: for looks and tests.
float AimAngle(const Cannon &c);
Vector2 Muzzle(const r36::Position &p, const Cannon &c);
Vector2 ShotVelocity(const Cannon &c);

}  // namespace snails
