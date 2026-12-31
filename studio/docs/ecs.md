# Games as Flecs worlds (r36_ecs.hpp)

A game's things are entities, their data are components, and its rules are systems ([Flecs](https://www.flecs.dev)
4.2, C++20). Use this for games that will grow: each feature is a component and a system or two, so a new request
("slimes that jump", "a key that opens doors") is a small, separate change, and the rules have tests that run in
seconds without a window.

**Follow the Flecs guide.** `r36 docs flecs` is its index. Read `r36 docs flecs rules.md` and
`r36 docs flecs mental-model.md` before writing Flecs code, then the file for the task at hand. The guide covers
Flecs itself; this page covers what r36 adds and how an r36 game is laid out. `examples/hill-hopper` (Hill
Hopper) is the reference.

## Layout and build

```
src/rules/      module `rules`: components, prefabs, systems. No drawing, no sounds (they run in tests)
src/main.cpp    module `looks` (sprites, animations, reactions to events), scenes, HUD, R36Run
tests/          GoogleTest files: the rules played without a window
assets/         Tiled maps whose object classes are prefab names
```

```cmake
project(mygame C CXX)
include(${R36_SDK}/cmake/r36.cmake)
r36_game(ECS
  SOURCES src/main.cpp
  RULES src/rules/rules.cpp        # built into the game and into the tests
  TESTS tests/rules_test.cpp)
```

`r36 test` builds the tests and runs them headless (GoogleTest options go after `--`, for example
`r36 test -- --gtest_filter=*Coin*`). It needs no window and no console.

## r36's modules

| Module | Import in | What it gives |
|---|---|---|
| `r36::sim` | game and tests (first) | `Position`, `Body` (arcade physics), `TileLayer` + `TileCollider` / `TileSensor`, `Contacts`, `Events<E>`, `Lifetime`, `ObjectSize`, singletons `Pad`, `Clock`, `Gravity`, `WorldBounds` |
| `r36::drawing` | game only | `Sprite`, `Label`, `CameraTarget` become 2D-layer objects; removing the component or the entity removes them |
| `r36::box2d` | game and tests, with `r36_game(BOX2D)` | Box2D bodies: `RigidBody`, `Collider`, `PhysicsScale`; contacts into `Contacts` (`r36 docs box2d`) |

`r36::Simulate(world, dt)` (in the scene's update) reads the buttons into `Pad` and runs fixed steps of 1/60 s.
Each step is one `world.progress(1/60)`, so systems always see `it.delta_time() == 1/60`. Tests call
`r36::Step(world, n)` after setting `Pad` (`world.get_mut<r36::Pad>().Hold(R36_A)`).

Phases within a step (the guide's mapping):

| Phase | Who | What |
|---|---|---|
| `OnLoad` | r36 | clock |
| `PostLoad` | r36 | clears `Contacts` and every `Events<E>` |
| `OnUpdate` | game rules | controls, AI: set `Body` velocities, start things |
| `OnValidate` | r36 | physics: moves bodies, stops them at tiles, bounds and solid bodies, fills `Contacts` |
| `PostUpdate` | game rules, r36 | consequences of contacts (pickups, hits, deaths); lifetimes |
| `PreStore` | game looks | animation choice and visual state from rules state |
| `OnStore` | r36, game looks | 2D-layer sync; reactions to events (sounds, particles, camera effects) |

## Structural changes inside systems

Inside a system, `it.world()` is the real world in read-only mode: adding or removing components through it
(`it.world().add<Tag>()`, also on singletons) aborts the game (`EcsWorldReadonly`). Change structure through
`it.stage()` (`it.stage().add<Tag>()`), through entities from the iterator (`it.entity(i)`), or through stored
handles made stage handles with `.stage(it)`. Reading with `it.world().try_get<T>()` is fine. (Flecs guide:
`r36 docs flecs systems/commands-and-staging.md`.)

## Contacts and events: buffers, not observers

The physics writes each contact of the step to the `r36::Contacts` singleton. Rules read it in `PostUpdate`:

```cpp
world.system<const r36::Contacts, Level, r36::Events<CoinTaken>>("TakeCoins").kind(flecs::PostUpdate)
    .each([](flecs::iter &it, size_t, const r36::Contacts &contacts, Level &level, r36::Events<CoinTaken> &taken) {
        for (const r36::Contact &c : contacts.Between<Player, Coin>()) {   // c.a has Player, c.b has Coin
            level.score += 10;
            taken.items.push_back({c.b.get<r36::Position>().x, c.b.get<r36::Position>().y});
            c.b.stage(it).destruct();      // stored handles change structure through .stage(it)
        }
    });
```

Rules tell the looks (and the tests) what happened through `r36::Events<E>`, one buffer per event type, registered
once with `r36::RegisterEvent<E>(world)` and cleared at the start of every step. The looks read them in `OnStore`;
tests read them after each step.

## Tiled maps and prefabs

- `r36::SpawnTileLayer(world, map, "ground", true)` makes an entity named `ground` owning the 2D-layer tile layer.
  `true` adds a `TileCollider` (tiles with the bool property `collides` stop bodies). Without it the layer does not
  stop anything. Add the `r36::TileSensor` tag (`layer.add<r36::TileSensor>()`) to a layer that is not a collider
  and every body whose box overlaps one of its non-empty tiles gets a `Contact` each step (`b` = the layer's
  entity, side `None`): hazard tiles, water, ladders. Decor layers without the tag cost nothing.
- `r36::SpawnMapObjects(world, map, "objects")`: an object whose Class is a prefab's name becomes an instance at
  the object's centre. A Body with no size takes the object's size (goals, doors). Properties named
  `Component.field` (for example `Patrol.speed`) set reflected fields, so level designers tune things per object.
- The rules module defines the prefabs with rule data; the looks module adds `Sprite` and `CameraTarget` to the
  same prefabs (`world.lookup("coin").set(r36::Sprite{...})`), so tests never need sprites.

## Debugging a running game

`r36 ecs [--sim] "<query>"` prints the matching entities as JSON while the game runs, in the Flecs query language
with module paths: `r36 ecs --sim "hopper.rules.Level"`, `r36 ecs "r36.sim.Position, hopper.rules.Slime"`,
`r36 ecs --sim "entity start"`. Components show their values when they have reflection (`.member(...)`).

## Costs (Hill Hopper written both ways, measured with its first, 16-pixel art)

| | 2D layer, C | Flecs |
|---|---|---|
| Console frame (`r36 bench`) | 7.1 ms (141 fps) | 7.4 ms (134 fps); update 0.19 → 0.50 ms |
| Rebuild after editing one file | 1.1 s | 2.1 s |
| Browser download (wasm) | 0.4 MB | 1.5 MB |
| First build of a game | 2 s | 16 s (Flecs itself, once) |

Everything else (drawing, draw calls) is the same: the 2D layer does the drawing either way.
