// r36_box2d.hpp: real physics for Flecs games, with Box2D v3 (through vphysics, sdk/third_party/vphysics).
//
// The basic physics of r36::sim (r36::Body: boxes that move, stop at tiles and push each other) is enough for
// most platformers and shooters. Use Box2D when things must tumble, stack, roll, swing or bounce realistically:
// crates, balls, ragdolls, ropes, cars. A game can use both; one entity uses one of them, never both.
//
//   CMakeLists.txt:  r36_game(ECS BOX2D SOURCES ... RULES ... TESTS ...)
//   rules:           world.import<r36::box2d>();   (it imports r36::sim; tests import it too)
//
// Everything here is in pixels, seconds and degrees, like the rest of r36: Positions, sizes, velocities
// (pixels/s), r36::Gravity (pixels/s²), angles (degrees, clockwise on the screen). The PhysicsScale singleton
// says how many pixels make one metre for Box2D. The full vphysics API (joints, ray casts, overlap queries,
// forces) works on the same entities, in metres: convert with ToMetres and ToPixels.
//
// An entity with Position, RigidBody and Collider gets its Box2D body when it appears (in PreUpdate). After
// every step the physics writes its Position, RigidBody's velocity, angle and onFloor, and the Sprite's angle;
// the pairs that touch go into r36::Contacts (the same buffer as the basic physics: Between<A, B> works). Tile
// layers with r36::TileCollider (SpawnTileLayer with collide) become solid for Box2D bodies too.
//
// Guide: r36 docs box2d. The library's own guide: r36 docs vphysics.
#pragma once

#include "r36_ecs.hpp"
#include "vphysics/bodies.h"
#include "vphysics/components.h"
#include "vphysics/queries.h"

#include <cstdint>

namespace r36 {

// How many pixels make one metre (a singleton; default 32: a 32-pixel tile is one metre). Box2D works best when
// the things that move are 0.1 to 10 metres (3 to 320 pixels at 32). Set it before the first body is made.
struct PhysicsScale {
    float pixelsPerMetre = 32;
};

enum class BodyKind : uint8_t {
    Dynamic,    // moved by gravity, pushes and hits (crates, balls, the player)
    Static,     // never moves (ground, walls, ledges)
    Kinematic,  // moves only at the velocity set on it (lifts, moving platforms); pushes dynamic bodies
};

// The entity's Box2D body. vx, vy, angle and spin are its starting motion; after that the physics writes them
// every step (read them; change the motion with SetVelocity, Push, Accelerate, SetSpin or Teleport).
struct RigidBody {
    BodyKind kind = BodyKind::Dynamic;
    float linearDamping = 0;         // slows it down in the air (1/s): 0 none, 1 gently, 5 like in honey
    float angularDamping = 0;        // slows its spinning (1/s)
    float gravityScale = 1;          // 0: floats, 2: falls twice as fast
    bool fixedRotation = false;      // never turns (characters)
    bool bullet = false;             // never passes through other moving bodies (small, fast things)
    // Starting motion, then written by the physics every step:
    float vx = 0, vy = 0;            // velocity, pixels per second (vy > 0 is down)
    float angle = 0;                 // degrees, clockwise on the screen
    float spin = 0;                  // degrees per second, clockwise
    bool onFloor = false;            // (written) a solid contact below it: it stands on something
};

enum class ColliderShape : uint8_t {
    Box,      // w x h
    Circle,   // diameter w
    Capsule,  // an upright pill w wide and h tall: characters (slides over tile seams without catching)
};

// The shape of the body, centred on the Position moved by (offsetX, offsetY). w = 0 (and h = 0) take the size of
// the Tiled object it was made from (ObjectSize: planks of any length from one prefab), or else of its Sprite frame.
struct Collider {
    ColliderShape shape = ColliderShape::Box;
    float w = 0, h = 0;
    float offsetX = 0, offsetY = 0;
    float density = 1;               // mass per area: heavier things push lighter ones
    float friction = 0.6f;           // 0: ice, 1: rubber
    float bounce = 0;                // 0: stops, 1: bounces back at full speed
    bool sensor = false;             // reports contacts, never collides (coins, zones, triggers)
    uint64_t category = 1;           // collision filter: two colliders touch when each one's category is in
    uint64_t mask = ~uint64_t{0};    //   the other's mask (bits named by the game: 1, 2, 4...)
};

// Hard hits in the last step (a singleton, refilled every step): two bodies that met faster than 32 pixels/s.
// `speed` is how fast they came together (pixels/s), so it says how hard: a crate dropped from 1 tile hits at
// about 200, a cannon ball at 1000. Rules read it in PostUpdate (enemies hurt by falling things, glass that
// breaks, crash sounds). Hits with a tile layer name the layer's entity.
struct Impact {
    flecs::entity a, b;
    float x, y;                      // where (pixels)
    float speed;                     // pixels per second
};
struct Impacts {
    std::vector<Impact> items;
    // The hits where one entity has A and the other has B, ordered so that a has A.
    template <typename A, typename B>
    std::vector<Impact> Between() const;
    // The hits on an entity with A, ordered so that a has A (b: what hit it, any entity).
    template <typename A>
    std::vector<Impact> On() const;
};

// The module: Box2D for the world (vphysics), bodies from RigidBody + Collider, tile layers, poses, contacts.
// world.import<r36::box2d>() before the game's modules (it imports r36::sim).
struct box2d {
    explicit box2d(flecs::world &world);
};

// Changing the motion (pixels, seconds, degrees). They work from systems and outside them; on an entity without
// a body yet (made this frame by a command) they do nothing.
void SetVelocity(flecs::entity e, float vx, float vy);
void Push(flecs::entity e, float dvx, float dvy);       // adds to the velocity at once: a jump, a kick, a shot
void Accelerate(flecs::entity e, float ax, float ay);   // for this step only: call it every step (engine, wind)
void SetSpin(flecs::entity e, float degreesPerSecond);
void Teleport(flecs::entity e, float x, float y);       // moves it (keeps its angle and velocity)
void Teleport(flecs::entity e, float x, float y, float angle);
float Mass(flecs::entity e);                            // kilograms (density x area in square metres)

// Between pixels and Box2D's metres, for the vphysics API (joints, queries, forces in newtons).
vphysics::Vec2 ToMetres(const flecs::world &world, float x, float y);
Vector2 ToPixels(const flecs::world &world, vphysics::Vec2 metres);

// --- inline

template <typename A, typename B>
std::vector<Impact> Impacts::Between() const {
    std::vector<Impact> out;
    for (const Impact &i : items) {
        if (!i.a.is_alive() || !i.b.is_alive()) continue;
        if (i.a.has<A>() && i.b.has<B>()) out.push_back(i);
        else if (i.b.has<A>() && i.a.has<B>()) out.push_back({i.b, i.a, i.x, i.y, i.speed});
    }
    return out;
}

template <typename A>
std::vector<Impact> Impacts::On() const {
    std::vector<Impact> out;
    for (const Impact &i : items) {
        if (!i.a.is_alive() || !i.b.is_alive()) continue;
        if (i.a.has<A>()) out.push_back(i);
        if (i.b.has<A>()) out.push_back({i.b, i.a, i.x, i.y, i.speed});
    }
    return out;
}

}  // namespace r36
