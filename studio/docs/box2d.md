# Box2D physics (r36_box2d.hpp)

Real physics for Flecs games: things that tumble, stack, roll, swing and bounce. r36 uses Box2D v3 through
**vphysics** (github.com/vworlds/vphysics, vendored in `sdk/third_party/vphysics`), a Flecs module that gives
entities Box2D bodies. `r36_box2d.hpp` puts it in r36's terms: pixels, degrees, `Position`, `Sprite`, Tiled
maps and `r36::Contacts`.

**Which physics?** The basic physics of `r36::sim` (`r36::Body`, `r36 docs ecs`) is enough for most
platformers and shooters: boxes that move, stop at tiles and push each other, with exact, simple control.
Use Box2D when the game is about physics: crates that topple, balls that roll down slopes, catapults, stacks,
chains and ropes, cars, ragdolls. A game can use both, but one entity uses one of them, never both.

Example: `examples/snails-vs-slugs` (Snails Vs Slugs: knock down buildings of wood, stone and crates so their pieces fall on
the slugs hiding inside; levels wider than the screen, with tests).

## Setting up

```cmake
r36_game(ECS BOX2D SOURCES src/main.cpp RULES src/rules/rules.cpp TESTS tests/rules_test.cpp)
```

```cpp
// rules module
world.import<r36::box2d>();                 // imports r36::sim and vphysics; tests import it too
world.set(r36::Gravity{0, 600});            // pixels/s², the same singleton the basic physics uses
world.set(r36::PhysicsScale{32});           // optional: pixels per metre (default 32)
```

Box2D works in metres. At 32 pixels per metre a 32-pixel tile is one metre, and Box2D is happiest when the
things that move are 0.1 to 10 metres (3 to 320 pixels). Keep the default unless things are much smaller or
bigger.

## Bodies

An entity with `Position`, `RigidBody` and `Collider` gets its Box2D body when it appears (in PreUpdate, before
the rules run). Put them on prefabs, so Tiled objects whose Class is the prefab's name get bodies too:

```cpp
world.prefab("crate").add<Crate>()
    .set(r36::RigidBody{})                                   // Dynamic by default
    .set(r36::Collider{.w = 48, .h = 48, .density = 1, .friction = 0.7f});
world.prefab("ball").add<Ball>()
    .set(r36::RigidBody{.bullet = true})
    .set(r36::Collider{.shape = r36::ColliderShape::Circle, .w = 28, .density = 6, .bounce = 0.3f});
world.prefab("hero").add<Player>()
    .set(r36::RigidBody{.fixedRotation = true})              // characters stay upright
    .set(r36::Collider{.shape = r36::ColliderShape::Capsule, .w = 24, .h = 40});
```

| `RigidBody` | |
| --- | --- |
| `kind` | `Dynamic` (moved by gravity and hits), `Static` (ground, walls), `Kinematic` (moves only at its own velocity: lifts, moving platforms) |
| `linearDamping`, `angularDamping` | slows it down (1/s): 0 none, 1 gently, 5 like in honey |
| `gravityScale` | 0 floats, 2 falls twice as fast |
| `fixedRotation` | never turns (characters) |
| `bullet` | never passes through other moving bodies (small, fast things) |
| `vx`, `vy`, `angle`, `spin` | its starting motion; then **written by the physics every step** (pixels/s, degrees clockwise, degrees/s) |
| `onFloor` | written: a solid contact below it |

| `Collider` | |
| --- | --- |
| `shape` | `Box` (w x h), `Circle` (diameter w), `Capsule` (an upright pill w x h: characters slide over tile seams without catching) |
| `w`, `h`, `offsetX`, `offsetY` | size and offset from the Position; `w = 0` (and `h = 0`) take the size of the Tiled object it was made from (`r36::ObjectSize`), or else the Sprite frame's |
| `density`, `friction`, `bounce` | mass per area (heavier pushes lighter), 0 ice .. 1 rubber, 0 stops .. 1 bounces back fully |
| `sensor` | reports contacts, never collides (coins, zones, triggers) |
| `category`, `mask` | collision filter: two colliders touch when each one's category is in the other's mask |

After every step the physics writes the `Position`, the `RigidBody`'s velocity, angle, spin and `onFloor`, and the
Sprite's angle (unless `fixedRotation`). **Never write the Position or `vx`/`vy` of a Box2D entity yourself:**
the next step overwrites them. Change the motion with these (pixels and degrees; they work in systems too):

| | |
| --- | --- |
| `r36::SetVelocity(e, vx, vy)` | set the velocity (a character's walking speed every step) |
| `r36::Push(e, dvx, dvy)` | add to the velocity at once: a jump, a kick, a shot |
| `r36::Accelerate(e, ax, ay)` | accelerate for this step only: call it every step (engines, wind) |
| `r36::SetSpin(e, degreesPerSecond)` | set the spin |
| `r36::Teleport(e, x, y[, angle])` | move it there (respawns, portals) |
| `r36::Mass(e)` | its mass in kg |

To change a body's shape (grow, shrink), change its `Collider` and remove `vphysics::Body`: the body is made
again next step, with its current motion. Removing `RigidBody` or `Collider` removes the body.

## Contacts

What touches what goes into `r36::Contacts` every step, each pair once, exactly like the basic physics, so the
rules read it the same way (in PostUpdate):

```cpp
world.system<const r36::Contacts>("Hits").kind(flecs::PostUpdate)
    .each([](const r36::Contacts &contacts) {
        for (const r36::Contact &c : contacts.Between<Crate, Ball>()) c.a.get_mut<Crate>().hit = true;
    });
```

A contact lasts as long as the two touch (every step), and `side` is the side of `a` that touches (from the
contact normal). Contacts with solid tiles name the tile layer's entity. Sensors report what is inside them.
For "began touching" moments, compare with the previous step in the rules, or read vphysics' own
`vphysics::StepEvents` (begin/end events: `r36 docs vphysics`).

## Impacts: how hard things hit

`r36::Impacts` (a singleton, refilled every step) lists the hard hits of the last step: two bodies that met
faster than 1 metre/s (32 pixels/s at the default scale), with `speed`, how fast they came together (pixels/s).
A crate dropped from one tile hits at about 200, a cannon ball at about 1000. Use it for damage from falling
things, glass that breaks, crash sounds:

```cpp
world.system<const r36::Impacts>("Hurt").kind(flecs::PostUpdate)
    .each([](const r36::Impacts &impacts) {
        for (const r36::Impact &i : impacts.On<Slug>())          // i.a: the slug, i.b: whatever hit it
            if (i.speed > 140) i.a.get_mut<Slug>().armor--;      // (Snails Vs Slugs also gives a short safe time:
                                                                   //  one crash is several hits in a row)
    });
```

`On<A>()` gives the hits on entities with A (b is anything, tiles included); `Between<A, B>()` the hits between
an A and a B. A thing resting on another does not hit it again: only the moment they meet counts.

## Tiled maps

`SpawnTileLayer(world, map, "ground", true)` makes the layer solid for Box2D bodies too:

- Solid tiles (bool property `collides` = true in the tileset) collide as their whole square. The squares are
  joined into outlines (Box2D chains), so balls and characters roll over the seams between tiles smoothly.
- A solid tile can have its own **collision shape**, drawn in Tiled's tile collision editor (in the tileset:
  select the tile, then Tile > Tile Collision Editor): rectangles, ellipses and polygons (Box2D uses a
  polygon's convex hull, at most 8 points). Then only those shapes collide. Use them for slopes, half tiles,
  thin bridges, round rocks. `R36TileShapes()` reads them (with the tile's flips applied).
- Objects of the map get `r36::ObjectSize` (their size in Tiled), and a Collider without a size takes it: one
  prefab ("wood") makes planks and posts of any length. Turn an object in Tiled and its body starts turned
  (`ObjectSize.angle`, added to the prefab's `RigidBody.angle`), its Sprite too: slanted planks, ramps, a zone or a
  fan's wind aimed diagonally (read `ObjectSize.angle` for the direction). Example: `examples/snails-vs-slugs/art/make_levels.py`.
- The body is made once, when the layer appears. After changing tiles (`R36SetTile`), remove
  `vphysics::Body` from the layer's entity to make it again.

The basic physics (`r36::Body`) treats every solid tile as its whole square, shapes or not.

## Tests

Tests import the rules (which import `r36::box2d`) and step the world as always (`r36::Step`): Box2D runs
headless and gives the same results every run (Box2D is deterministic; r36 builds it without multiply-add
contraction, as Box2D asks, so the laptop, the console and the browser should agree too). Let things settle before checking where they rest (a few hundred steps).

## Beyond r36's layer: vphysics

Joints (rods, springs, ropes), ray casts ("can the guard see the player?"), overlap queries ("is there room
here?"), forces in newtons, contact begin/end and hit events, snapshots: the vphysics API works on the same
entities, in metres and radians. Convert with `r36::ToMetres(world, x, y)` and `r36::ToPixels(world, v)`.
Read `r36 docs vphysics` (its guide, and what never to do: never keep shape handles across steps, never write
`vphysics::Motion`, never destroy bodies yourself).

```cpp
// A rope between two crates: a distance joint (a rod or spring), as an entity that dies with either crate.
vphysics::create_distance_joint(world.entity(), a, b, {.length = 2.0, .spring = true, .hertz = 4});
// What is under the player's feet, up to 10 pixels down?
auto hit = vphysics::ray_cast_closest(world, r36::ToMetres(world, p.x, p.y + 20),
                                      r36::ToMetres(world, p.x, p.y + 30));
```

## Costs

Snails Vs Slugs on the R36 (a two-storey hut collapsing, 16 pieces, 3 slugs, a heavy ball, the tile outlines):
57 to 61 fps, the rules and physics taking 1.5 to 2.9 ms per frame. Box2D adds about 250 KB to a web download (1.71 MB for Snails Vs Slugs,
1.47 MB for Hill Hopper without it) and a few MB to the console binary (debug information).
