# Tooling: explorer, statistics, reflection, script, build flags

## Build configuration

| Build                | Use                                                                                                            |
| -------------------- | -------------------------------------------------------------------------------------------------------------- |
| Debug (no `NDEBUG`)  | **Daily development.** Enables the asserts that catch almost every mistake described in this guide. Slower.    |
| `FLECS_SANITIZE`     | Tests and bug hunts. Much slower, extra consistency checks.                                                    |
| Release (`-DNDEBUG`) | Shipping and benchmarking only. Asserts are removed: API misuse becomes memory corruption instead of an error. |

Useful defines (must be identical for `flecs.c` and every file including `flecs.h`; put them in the build system):

| Define                                 | Effect                                                                        |
| -------------------------------------- | ----------------------------------------------------------------------------- |
| `FLECS_CPP_NO_AUTO_REGISTRATION`       | using an unregistered component asserts instead of registering it on the spot |
| `FLECS_KEEP_ASSERT`                    | keep asserts in release builds                                                |
| `FLECS_SOFT_ASSERT`                    | log instead of abort on recoverable errors                                    |
| `FLECS_NO_REST`, `FLECS_NO_HTTP`       | strip the web server from shipping builds                                     |
| `FLECS_CUSTOM_BUILD` + `FLECS_<ADDON>` | build only selected addons                                                    |
| `FLECS_CREATE_MEMBER_ENTITIES`         | needed for member-value queries, metrics and alerts on members                |
| `FLECS_ACCURATE_COUNTERS`              | exact statistics under multithreading, at a cost                              |

Compile `flecs.c` as C (`-std=gnu99`) and your code as C++17 or later. Link `-lpthread -lm` (and `-lrt`) on Linux, `ws2_32 dbghelp` on Windows.

## Explorer

```cpp
flecs::world world(argc, argv);
world.import<flecs::stats>();        // optional: statistics history
world.set<flecs::Rest>({});          // REST server, default port 27750
while (world.progress()) { }
// or: world.app().enable_rest().enable_stats().target_fps(60).run();
```

Open https://www.flecs.dev/explorer while the game runs. It shows entities, components (those with reflection data show values and are editable), queries, systems with timings, the pipeline with its merges, tables, and a script editor. Both first-party games enable it unconditionally in development.

Requests are served from inside `progress()`. The embedded server is for development; the docs say not to use it in production.

REST endpoints worth knowing when scripting checks: `/tables` (every table with type and entity count), `/queries` (every named query and system with timing and matched counts), `/stats/world`, `/stats/pipeline`, `/query?expr=...&query_plan=true`.

## Measuring a schema

Measure these, not just frame time. All are available without the stats module:

```cpp
const flecs::world_info_t* info = world.get_info();
// info->table_count, table_create_total, table_delete_total  → table churn
// info->pair_id_count                                        → relationship target explosion
// info->merge_count_total, merge_time_total                  → cost of sync points
// info->cmd.add_count, remove_count, delete_count, ...       → structural commands issued
// info->system_time_total, frame_time_total

ecs_query_count_t c = ecs_query_count(system.query());
// c.entities / c.tables  → average entities per table for THIS system

ecs_table_histogram_t h = ecs_table_histogram_get(world);   // tables bucketed by entity count
flecs::string plan = query.plan();                           // how a query is evaluated
```

| Question                                | Look at                                                                                                                        |
| --------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------ |
| Is a hot system fragmented?             | `entities / tables` of its query. Thousands of entities in dozens of tables is healthy. An average near 1 is the problem case. |
| Is a relationship exploding the schema? | `pair_id_count` and `table_count` growing with entity count or playtime                                                        |
| Is something churning structure?        | `table_create_total` / `table_delete_total` and command counts rising every frame                                              |
| Are sync points expensive?              | merge count and merge time; the schedule printed by `flecs::log::set_level(1)`                                                 |
| Which system is slow?                   | explorer pipeline view, or `/stats/pipeline`                                                                                   |

Notes:

- Raw `table_count` is a poor signal by itself: an empty world with all addons and stats already has several hundred tables.
- Empty tables are kept. `ecs_delete_empty_tables(world, &desc)` reclaims them (it takes a descriptor struct in 4.2); `world.shrink()` frees unused memory. Per the header, many empty tables cost memory but do not slow the ECS.
- Benchmark in a release build, with a representative world, after warm-up. Compare alternatives at the same entity count, and include the pathological shape (many parents, many targets) you expect at scale.

When two schemas are both plausible, build both for a few thousand entities and compare tables matched by the hot queries, memory and frame time. That takes less time than arguing from first principles.

## Reflection

Reflection is opt-in and manual in C++ (only enum constants are discovered automatically). It is required for a component to be shown with values in the explorer, assigned from script, or serialised to JSON.

```cpp
world.component<Position>()
    .member(&Position::x, "x")
    .member(&Position::y, "y");

world.component<Unit>()
    .member(&Unit::team, "team")                                   // enum member
    .member(flecs::Entity, "target", 0, offsetof(Unit, target));   // entity_t shown as an entity
```

`std::string`, `std::vector` and wrappers need an opaque-type registration; see the `examples/cpp/reflection` directory in the Flecs repository (`ser_std_string`, `ser_std_vector`, `ser_opaque_type`).

Register reflection for components that are tuning data, gameplay state worth inspecting, or part of saves. Skip it for handles and scratch data.

## Flecs script for content

Flecs script is a declarative language for defining entities, prefabs and scenes. It is data, not gameplay logic. Both first-party games keep all content in it: prefabs, variants, level layout, tuning constants, camera and UI setup.

```
using game.components               // the module that registered the components

prefab Orc {
  MaxHealth: {80}
  Speed: {2.5}
  body { LocalPos: {0, 1} }          // prefab child
}

prefab OrcBoss : Orc {
  MaxHealth: {400}
}

for i in 0..5 {
  "orc_{i}" : Orc { Position: {i * 3, 0} }
}
```

```cpp
world.script_run_file("assets/units.flecs");                       // run once; returns 0 on success

flecs::entity s = world.script("level1").filename("assets/level1.flecs").run();   // managed script
world.script_reload(s);                                            // re-read and reconcile
```

Facts:

- A component must have reflection data to be given a value in script. Tags and valueless adds work without.
- Components are addressed by their Flecs path, which follows the module that registered them.
- A managed script owns the entities it created: on reload, entities the new version no longer defines are deleted, changed ones are updated. There is no file watcher; call `script_reload` yourself (or edit from the explorer).
- **Children of script-defined prefabs use `Parent` storage by default**, so instance children are unnamed and `inst.lookup("body")` fails. Use `inst.target(PrefabChild)`. The annotation `@tree ChildOf` selects the other storage.
- Templates (`template Name { prop ... }`) are parameterised, re-evaluated per instance when a property changes. Use them for procedural assets in moderate numbers, and plain prefabs for anything spawned in bulk.
- Script syntax changed in 4.2: `const x = 1.0`, `const x: f32 = 1.0`, `prop p: f32 = 4.0`, `struct Position(x: f32, y: f32)`. Older forms (`const x: 1.0`, `prop p = f32: 4.0`) and the `slot` keyword are parse errors. Most public script examples predate this.

Whether to use script is a project decision. The guide's schema advice applies identically to prefabs authored in C++.

## Other addons, briefly

- **Metrics**: expose component members as gauges/counters to the explorer. **Alerts**: queries that flag invalid states ("has `Velocity` but no `Position`") during development. Both need `FLECS_CREATE_MEMBER_ENTITIES` for member-based use.
- **Doc**: `e.set_doc_name("Gun turret")`, `set_doc_brief(...)`: display names that need not be unique; the first-party games read them back for UI text.
- **Units**: annotate members with units for nicer explorer display.
