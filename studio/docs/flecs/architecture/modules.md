# Modules and project layout

A module is a C++ struct whose constructor registers components, systems, observers, prefabs and queries. `world.import<T>()` runs it once per world.

## Pattern

```cpp
namespace game {

// ---- components module: data definitions only
struct Position { float x, y; };
struct Velocity { float x, y; };

struct components {
    components(flecs::world& world) {
        world.module<components>();
        world.component<Position>();
        world.component<Velocity>().add(flecs::With, world.component<Position>());
    }
};

// ---- systems module: imports the data it works on, defines behaviour
struct movement {
    flecs::query<const Position> all_positions;       // a module may hold state, e.g. stored queries

    movement(flecs::world& world) {
        world.module<movement>();
        world.import<components>();                    // dependency; importing twice is a no-op

        all_positions = world.query_builder<const Position>("AllPositions").build();

        world.system<Position, const Velocity>("Move")
            .each([](flecs::iter& it, size_t, Position& p, const Velocity& v) {
                p.x += v.x * it.delta_time();
                p.y += v.y * it.delta_time();
            });
    }
};

}

int main() {
    flecs::world world;
    world.import<game::movement>();
    const game::movement& m = world.get<game::movement>();   // the module instance is a singleton
}
```

Facts:

- Everything created inside the constructor after `world.module<T>()` becomes a child of the module entity: `game::movement::Move`. A component's path follows the module that **registered** it, not its C++ namespace. Paths matter for script, JSON and the explorer, so register each component in exactly one known place.
- `world.import<T>()` is idempotent. Modules import what they depend on without coordination.
- The module struct is stored as a singleton with a stable address. `world.get<T>()` returns it; its destructor runs at world teardown. Use it to expose phases, pipelines and stored queries.
- `world.entity<T>().disable()` on a module entity disables all its systems and observers.
- Systems that match nothing are dormant, so importing a module with unused systems costs nothing per frame.

## Layout rules

1. **Organise modules around features**, not around kinds of code: `transform`, `movement`, `combat`, `inventory`, `ai`, `rendering`, `physics`, `input`, `ui`.
2. **Split data from behaviour** for features that integrate an external system or may be swapped: a `components.physics` module with only component definitions, and a `systems.physics` module that imports it and implements them. Game code depends only on the components module, so the implementation can be replaced. The design notes call this "a powerful pattern".
3. **Dependencies go through components.** A module may read and write another module's components. It should not reference another module's systems or rely on their names.
4. **Ordering is controlled at phase and module level only.** Within a phase, a module's systems run in creation order, and systems of modules imported earlier run earlier. Import a dependency at the top of the constructor if its systems must run before yours in the same phase. Anything stronger is a phase difference: [../systems/pipeline.md](../systems/pipeline.md).
5. **Everything is registered at startup.** All `import` calls happen before any gameplay entity is created or deleted. This keeps system order stable (no recycled ids), lets traits be applied before use, and is a precondition for multithreading.
6. **Register every component explicitly with its traits** in its module, even plain ones. Consider building with `FLECS_CPP_NO_AUTO_REGISTRATION` so a forgotten registration is an assert instead of an accidental registration in the wrong scope.
7. **Create auxiliary queries in the constructor** and keep them in the module struct or a singleton.
8. **Content is not code.** Prefabs, level layout and tuning values belong in data (Flecs script or your own loader) loaded after modules are imported. Both first-party games keep all content in script and only types and logic in code.

## Suggested module set

| Module                             | Owns                                                                       |
| ---------------------------------- | -------------------------------------------------------------------------- |
| `core`                             | game clock, game state enum, event buffer singletons, bucket/root entities |
| `transform`                        | local/world transform components, propagation system                       |
| `movement`                         | velocity, steering outputs, integration                                    |
| `physics` (components + systems)   | collider and body specs, handles, bridge observers, step and sync systems  |
| `combat`                           | health, damage, teams, hit detection and application                       |
| `ai`                               | state, targets, perception, thinking systems                               |
| `inventory`                        | items, containment relationship, equipment                                 |
| `rendering` (components + systems) | mesh/material handles, visibility, extraction                              |
| `input`                            | input snapshot singleton, intent components                                |
| `game`                             | imports everything; registers prefabs or loads content                     |

Start with fewer. One module holding everything is fine for a small game: one first-party game is a single module in a single file, and another is one module whose constructor calls a dozen per-feature init functions in dependency order. Split when a feature needs to be swapped, reused or disabled as a unit.

## File layout

```
src/
  components/      one header per feature: plain structs, no Flecs calls needed
  modules/         one .cpp per module: registration + systems
  content/         prefab and level loading
  main.cpp         world, imports, content, loop
assets/            script / data files
```

Components as plain structs in headers keep compile times down and let non-ECS code (tools, serialisers) use them.
