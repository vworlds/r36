// r36_ecs.hpp - games as Flecs worlds (https://www.flecs.dev, v4.2). Follow the Flecs guide (`r36 docs flecs`):
// its rules apply to game code, and this file follows them too. r36 adds two modules:
//
//   r36::sim      the parts every game's rules need, without a window (tests use it): positions, arcade physics
//                 against Tiled tile layers, contacts and game events as buffers, lifetimes, the clock, buttons
//                 as data, Tiled objects spawned from prefabs.
//   r36::drawing  only in the game: Sprite, Label and CameraTarget become 2D-layer objects (r36_2d.h) that
//                 follow their entities; removing the component or the entity removes them.
//
//   flecs::world world;
//   world.import<r36::sim>();                         // first, then the game's rules module(s)
//   world.import<r36::drawing>();                     // the game only, not the tests
//   world.import<game::rules>();
//   // every frame, in the scene's update:  r36::Simulate(world, dt);
//
// One call to Simulate runs as many fixed steps of 1/60 s as dt holds: each step is one world.progress(1/60),
// so systems see it.delta_time() == 1/60 and the game plays the same everywhere (tests are exact). Phases in a
// step, as the guide maps them:
//   PostLoad    r36 clears the contact and event buffers of the previous step
//   OnUpdate    game rules: controls, AI, movement intentions (set Body velocities)
//   OnValidate  r36 physics: moves bodies, stops them at tiles and solid bodies, fills r36::Contacts
//   PostUpdate  game consequences: read Contacts (pickups, hits, deaths); r36 lifetimes
//   PreStore    game looks: animation choice from state (game only)
//   OnStore     r36 drawing sync; game reactions to events (sounds, particles, camera effects)
//
// Reading state while the game runs: `r36 ecs "r36.sim.Position, game.rules.Enemy"` prints the matching
// entities as JSON (components show their values when they have reflection: .member(&Enemy::hp, "hp")).
#pragma once

#if !defined(__cplusplus)
#error "r36_ecs.hpp is C++: use main.cpp (r36 new --ecs makes such a game)"
#endif

#include <cstdint>
#include <string>
#include <vector>

#include "flecs.h"
#include "r36.h"

namespace r36 {

// ---------------------------------------------------------------------------------------------------------------
// r36::sim: components (works without a window)

// Where a thing is: the centre of its sprite and of its body box, in world pixels.
struct Position {
    float x = 0, y = 0;
};

// Which side of an entity touched something.
enum class Side : uint8_t { None, Top, Bottom, Left, Right };

// Sides that are stopped (several at once: a wall and the floor).
struct Sides {
    bool top = false, bottom = false, left = false, right = false;
    bool Any() const { return top || bottom || left || right; }
};

// A box that moves and collides (Phaser's arcade body). The box is w x h, centred on the Position and moved by
// (offsetX, offsetY); w = 0 takes the size of the entity's Sprite frame. Every two solid bodies push each other
// apart; a sensor only reports contacts (coins, enemies you walk into, triggers).
struct Body {
    float w = 0, h = 0, offsetX = 0, offsetY = 0;
    float vx = 0, vy = 0;            // velocity, pixels per second (vy > 0 is down)
    float ax = 0, ay = 0;            // acceleration
    float dragX = 0, dragY = 0;      // slows the velocity to 0 when there is no acceleration (pixels/s²)
    float maxVx = 0, maxVy = 0;      // speed limits (0: none)
    float bounce = 0;                // 0: stops at walls, 1: bounces back at full speed
    bool gravity = true;             // pulled by the Gravity singleton
    bool immovable = false;          // other bodies do not push it (walls, platforms, still enemies)
    bool sensor = false;             // never pushes or is pushed; tiles still stop it
    bool tiles = true;               // stopped by solid tiles (TileCollider layers)
    bool worldBounds = false;        // stays inside the WorldBounds singleton
    bool enabled = true;             // false: does not move or collide at all (a flag that flips: a field)
    // Set by the physics every step:
    bool onFloor = false;            // standing on a tile or a solid body
    Sides blocked;                   // sides stopped by tiles or the world bounds this step (blocked.left...)
    Sides touching;                  // sides pushed by other solid bodies this step
};

// The world's settings (singletons: world.set(r36::Gravity{0, 900})).
struct Gravity {
    float x = 0, y = 0;
};
struct WorldBounds {                 // for bodies with worldBounds (default: none)
    float x = 0, y = 0, w = 0, h = 0;
};

// A Tiled tile layer as an entity (SpawnTileLayer makes it). It owns the 2D-layer tile layer: removing the
// entity removes it. visible: drawn (in the game).
struct TileLayer {
    R36TileLayer *layer = nullptr;   // (a handle: the 2D layer owns the object)
    int depth = 0;
    bool visible = true;
    long generation_ = 0;            // (internal: the 2D layer's objects this handle belongs to)
};

// A tile layer whose solid tiles stop bodies (tiles with the bool property `collides`, or every tile when all).
struct TileCollider {
    bool all = false;
};

// A tag for a tile layer that reports overlaps (hazard tiles, water, ladders): each body whose box overlaps one of
// its non-empty tiles gets a contact with it every step. Opt-in, like R36AddOverlap in the 2D layer.
struct TileSensor {};

// One contact of this step: a touched b (another body, or a TileCollider layer's entity), on a's side `side`.
// A TileLayer with the TileSensor tag (and no TileCollider) does not stop bodies: each body whose box overlaps one
// of its non-empty tiles gets a contact with b = the layer's entity and side None, every step.
// The entities are world handles: change them from a system with a.stage(it) (guide: commands-and-staging).
struct Contact {
    flecs::entity a, b;
    Side side;
};

// The contacts of this step (a singleton buffer, filled by the physics in OnValidate). Read it in PostUpdate:
//   world.system<const r36::Contacts, Level>("TakeCoins").kind(flecs::PostUpdate)
//       .each([](flecs::iter &it, size_t, const r36::Contacts &contacts, Level &level) {
//           for (const r36::Contact &c : contacts.Between<Player, Coin>()) { level.score++; c.b.stage(it).destruct(); }
//       });
struct Contacts {
    std::vector<Contact> items;      // each pair of bodies once; a tile stop (or overlap) once, with a = the body
    // The contacts where one entity has A and the other has B, ordered so that a has A (side: a's side).
    // Returns a new vector each call: fine for a few calls per step; in a hot loop, filter `items` yourself.
    template <typename A, typename B>
    std::vector<Contact> Between() const;
};

// Game events: a buffer singleton per event type, cleared at the start of every step. Rules push, the game's
// looks and sounds (and tests) read. Register each type once, in the module that defines it:
//   struct CoinTaken { float x, y; };
//   r36::RegisterEvent<CoinTaken>(world);
//   ... a system with an r36::Events<CoinTaken> & term: events.items.push_back({p.x, p.y});
//   ... in OnStore (game only): for (const CoinTaken &c : events.items) R36PlaySfx(R36_SFX_COIN);
template <typename E>
struct Events {
    std::vector<E> items;
};
template <typename E>
void RegisterEvent(flecs::world &world);

// The size and turn of the Tiled object an entity was made from (SpawnMapObjects; objects with a size). A Body or
// a Box2D Collider without a size takes it, so one prefab makes planks, zones or doors of any size. `angle` is the
// object's rotation in Tiled (degrees, clockwise, around its centre, the Position): a Sprite is drawn turned by it
// and a Box2D body starts turned by it (Body, the simple physics, stays upright).
struct ObjectSize {
    float w = 0, h = 0;
    float angle = 0;
};

// Removes the entity when the time runs out (shots, sparks, a squashed enemy).
struct Lifetime {
    float seconds = 0;
};

// The buttons, as data (a singleton). Simulate fills it from the real buttons; tests set it with Hold.
// Pressed is true only in the first step after the button went down.
struct Pad {
    bool down[R36_BUTTON_COUNT] = {};
    bool pressed[R36_BUTTON_COUNT] = {};
    float stickX = 0, stickY = 0;    // left stick (follows the d-pad too), -1..1
    bool Down(R36Button b) const { return down[b]; }
    bool Pressed(R36Button b) const { return pressed[b]; }
    void Hold(R36Button b, bool on = true) { pressed[b] = on && !down[b]; down[b] = on; }   // (tests)
};

// Game time (a singleton): seconds simulated so far, and the step count.
struct Clock {
    double time = 0;
    int64_t steps = 0;
    double pending = 0;              // (time gathered toward the next step)
};

constexpr float kStep = 1.0f / 60.0f;

// The module: components (with reflection and the Singleton trait on singletons), physics, lifetimes, clock,
// buffers. world.import<r36::sim>() before the game's modules.
struct sim {
    explicit sim(flecs::world &world);
};

// Reads the buttons into Pad and runs as many fixed steps as `dt` holds (at most 15 per call).
void Simulate(flecs::world &world, float dt);
// Fixed steps of the rules (tests: set Pad, then Step as often as needed).
void Step(flecs::world &world, int steps = 1);

// Tiled maps: a tile layer as an entity named like the layer (TileLayer, plus TileCollider with collide; show:
// drawn), and the map's objects as entities. For each object whose Class is the name of a prefab
// (world.prefab("slime")...), an instance is made at the object's centre (Position), named like the object if
// that name is unique. Objects with a size get ObjectSize; a Body (or a Box2D Collider) with no size takes it
// (zones, goals, doors, planks of any length). Custom properties
// named "Component.field" set that field (it needs reflection: .member(&Patrol::speed, "speed")). Returns how
// many were made. Call these outside systems, after every module is imported (guide rule 3).
flecs::entity SpawnTileLayer(flecs::world &world, R36Tilemap *map, const char *layer, bool collide,
                             bool show = true);
int SpawnMapObjects(flecs::world &world, R36Tilemap *map, const char *objectLayer);

// ---------------------------------------------------------------------------------------------------------------
// r36::drawing: only in the game (tests do not import it). Specs the game sets; r36 makes and updates the
// 2D-layer objects in OnStore and removes them with the component (or the entity, or the world).

// A picture from a sheet (r36_2d.h: R36LoadSheet), centred on the Position. anim: an animation key to play
// (changing it starts the new one; nullptr: show `frame`). An animation that does not loop plays once and stays on
// its last frame: to play it again, set anim to nullptr (or another key) for a step. Use string literals (keys
// that never go away).
struct Sprite {
    const char *sheet = nullptr;
    int frame = 0;
    const char *anim = nullptr;
    int depth = 0;                   // higher is in front
    float offsetX = 0, offsetY = 0;  // drawn this far from the Position (bobbing, wobble: looks, not rules)
    bool flipX = false, flipY = false;
    float angle = 0, scaleX = 1, scaleY = 1, alpha = 1;
    Color tint = WHITE;
    bool visible = true;
    float scrollFactor = 1;          // 0: fixed on the screen
    R36BlendMode blend = R36_BLEND_NORMAL;
};

// Text at the Position (top-left, or centred with centerX), redrawn only when it changes.
struct Label {
    std::string text;
    R36TextStyle style = {};
    int depth = 100;
    bool centerX = false;
    float scrollFactor = 0;          // default: fixed on the screen (HUD)
    float alpha = 1;
    bool visible = true;
};

// The camera follows the entity with this and a Sprite (Phaser: startFollow). Changing it while it is followed
// works (offsetY to look up or down, say). offsetX/offsetY > 0 put the target left of / above the centre.
struct CameraTarget {
    float lerpX = 0.15f, lerpY = 0.15f, offsetX = 0, offsetY = 0;
};

// The module. One world draws at a time; a new scene is a new world (R36StartScene plus a fresh world in the
// scene's create: objects the 2D layer already removed are not removed twice).
struct drawing {
    explicit drawing(flecs::world &world);
};

// The 2D-layer sprite of an entity with a Sprite (for effects the component lacks), or nullptr before the
// first OnStore after it got its Sprite.
R36Sprite *SpriteOf(flecs::entity e);

// ---------------------------------------------------------------------------------------------------------------
// (implementation of the templates)

template <typename A, typename B>
std::vector<Contact> Contacts::Between() const {
    std::vector<Contact> out;
    for (const Contact &c : items) {
        if (!c.a.is_alive() || !c.b.is_alive()) continue;
        if (c.a.has<A>() && c.b.has<B>()) {
            out.push_back(c);
        } else if (c.b.has<A>() && c.a.has<B>()) {
            Side s = c.side == Side::Left ? Side::Right : c.side == Side::Right ? Side::Left
                   : c.side == Side::Top ? Side::Bottom : c.side == Side::Bottom ? Side::Top : Side::None;
            out.push_back({c.b, c.a, s});
        }
    }
    return out;
}

template <typename E>
void RegisterEvent(flecs::world &world) {
    world.component<Events<E>>().add(flecs::Singleton);
    world.set(Events<E>{});
    world.system<Events<E>>().kind(flecs::PostLoad).each([](Events<E> &events) { events.items.clear(); });
}

}  // namespace r36
