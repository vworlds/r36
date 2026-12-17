# Stale API: what not to write for Flecs 4.2

Most Flecs code available online, including the public example games and parts of the official docs, predates 4.2. Code generated from memory of older versions will contain the left column. Use the right column.

`docs/MigrationGuide.md` in the Flecs repository covers only v3 → v4. It does not list the 4.1 → 4.2 changes below.

## Removed or renamed in 4.2

| Old                                                                     | 4.2                                                                                                             |
| ----------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------- |
| `world.defer_begin()` / `world.defer_end()` / `world.defer([&]{ ... })` | `flecs::world stage = world.get_stage(0);` ... operate through `stage` or `e.stage(stage)` ... `stage.merge();` |
| `world.defer_suspend()` / `defer_resume()`                              | in an `immediate` system: `it.world()` executes now, `it.stage()` queues                                        |
| `world.is_deferred()`                                                   | `world.is_stage()`                                                                                              |
| `e.mut(it)`, `e.mut(stage)`                                             | `e.stage(it)`, `e.stage(stage)`, `e.stage()`                                                                    |
| `it.world().entity()` to spawn inside a system                          | `it.stage().entity()` (`it.world()` is now the real, read-only world)                                           |
| `flecs::Override`, `(OnInstantiate, Override)`                          | `flecs::Copy`, `(OnInstantiate, Copy)` (and it is the default)                                                  |
| `flecs::SlotOf`, `.slot_of(...)`, `.slot()`, script `slot Name {}`      | `Parent`-storage prefab children + `inst.target(PrefabChild)`                                                   |
| `world.scope<T>().entity()`, `flecs::scoped_world`                      | `world.entity().child_of<T>()` or `world.scope<T>([&]{ ... })`                                                  |
| `.term<T>().singleton()`, `.singleton()`, query DSL `T($)`              | `world.component<T>().add(flecs::Singleton)` and a plain term; or `.term_at(i).src<T>()`                        |
| `flecs::Union`                                                          | `flecs::DontFragment` + `flecs::Exclusive`                                                                      |
| `world.with(...)` scopes, `ecs_set_with` / `ecs_get_with`               | add the id explicitly                                                                                           |
| `ECS_ENTITY`, `ECS_PREFAB` macros                                       | `ecs_entity(...)`; in C++ `world.entity()`, `world.prefab()`                                                    |
| `ecs_delete_empty_tables(world, 0, 0, 10, 0, 0)`                        | `ecs_delete_empty_tables(world, &desc)` with `ecs_delete_empty_tables_desc_t`                                   |
| script `const x: 1.0`, `prop p = f32: 4.0`, `struct P { x = f32 }`      | `const x = 1.0`, `prop p: f32 = 4.0`, `struct P(x: f32)`                                                        |

## Changed in v4 (still commonly written the v3 way)

| Old (v3)                                                       | v4                                                                                         |
| -------------------------------------------------------------- | ------------------------------------------------------------------------------------------ |
| `const T* p = e.get<T>();`                                     | `const T& v = e.get<T>();` (asserts if missing) or `const T* p = e.try_get<T>();`          |
| `T* p = e.get_mut<T>();` to add-or-get                         | `T& v = e.ensure<T>();` (adds) or `e.get_mut<T>()` (asserts if missing)                    |
| `q.iter([](flecs::iter& it, Position* p) { ... })`             | `q.run([](flecs::iter& it) { while (it.next()) { auto p = it.field<Position>(0); ... } })` |
| `it.term<T>(1)`, `it.column<T>(1)`, `it.field<T>(1)` (1-based) | `it.field<T>(0)` (0-based)                                                                 |
| `world.filter<...>()`, `world.rule<...>()`                     | `world.query<...>()`                                                                       |
| `.term<T>().oper(flecs::Not)`                                  | `.without<T>()`                                                                            |
| `.term<T>().set(flecs::Parent)`, `flecs::Cascade` flags        | `.term_at(i).up()`, `.parent()`, `.cascade()`                                              |
| `.up()` meaning "follow `IsA`"                                 | `.up()` follows `ChildOf`; write `.up(flecs::IsA)`                                         |
| prefab components shared with instances by default             | **copied by default**; mark `(OnInstantiate, Inherit)` to share                            |
| `set_override<T>()`, `add_override<T>()`, `override<T>()`      | `set_auto_override<T>()`, `auto_override<T>()`                                             |
| `e.disable<T>()` on any component                              | component needs the `CanToggle` trait                                                      |
| `.no_readonly()`                                               | `.immediate()`                                                                             |
| `flecs::UnSet` event                                           | `flecs::OnRemove`                                                                          |
| `world.snapshot()`                                             | removed; no replacement                                                                    |

## Easy to get wrong even when current

| Mistake                                                                 | Correct                                                                                       |
| ----------------------------------------------------------------------- | --------------------------------------------------------------------------------------------- |
| `world.query<T>()` assumed cached                                       | uncached unless named, `.cached()`, or using `order_by`/`group_by`/`cascade`/`detect_changes` |
| `.cache_kind(flecs::QueryCacheAll)` as a default                        | `.cached()`; `QueryCacheAll` fails for many ordinary queries                                  |
| `e.is_valid()` assumed true for a deleted handle                        | in 4.2 `is_valid()` is false unless the entity is alive                                       |
| `world.set(Singleton{})` assumed enough for query matching              | also `world.component<T>().add(flecs::Singleton)`                                             |
| `e.add(Enum::Value)` and `e.set<Enum>(Enum::Value)` treated as the same | pair (structure) versus value (data)                                                          |
| `parent.get<T>()` on a `const flecs::Parent&`                           | `world.entity(parent.value).get<T>()`                                                         |
| `inst.target_for<T>()`                                                  | `inst.target_for<T>(flecs::IsA)`                                                              |
| `sys.run(dt)` on a non-const `flecs::system`                            | `const flecs::system s = ...; s.run(dt);`                                                     |
| `it.field<T>(i)` on a `Sparse` / `DontFragment` term                    | `it.field_at<T>(i, row)`                                                                      |
| `flecs::OnDelete` used as an event                                      | it is a cleanup trait; observe `flecs::OnRemove`                                              |
| `.group_by(...)` assumed to iterate groups in id order                  | add `.query_flags(EcsQueryGroupByOrdered)` or iterate `set_group(id)`                         |
| `world.get<flecs::WorldSummary>()`                                      | `world.entity(flecs::World).get<flecs::WorldSummary>()`                                       |
| `e.child_of(prefab)` children on a prefab spawned many times            | `world.prefab(flecs::Parent{prefab}, "Name")`                                                 |

## Public example code by version

| Source                                     | Targets                                        | Usable on 4.2 as written                                      |
| ------------------------------------------ | ---------------------------------------------- | ------------------------------------------------------------- |
| Flecs repository `examples/cpp`            | 4.2                                            | yes; some comments still describe v3 prefab sharing           |
| `SanderMertens/flecs-games`                | 4.2-era, C + script                            | patterns yes; cannot be built (private engine)                |
| `SanderMertens/tower_defense`              | 4.1.1, C++ + script                            | no: `scope<T>()` chaining, `slot`/`SlotOf`, old script syntax |
| `flecs-hub/flecs-game` and sibling modules | 4.0/4.1, C                                     | no: `$` singleton notation                                    |
| `SanderMertens/flecs_not_for_dummies`      | 3.0, slides                                    | concepts only                                                 |
| The Forge ECS unit test                    | 3.0 C API; removed from the repository in 2024 | no                                                            |
| `SanderMertens/ecs_pong`                   | v1 (2019)                                      | no                                                            |
