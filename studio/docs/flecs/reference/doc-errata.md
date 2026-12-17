# Errata: where the official 4.2 docs and examples are wrong or stale

Found while verifying this guide against the v4.2.0 source. Paths are relative to the Flecs repository. Line numbers are for the v4.2.0 tag. When the docs and the source disagree, the source is right. Each item was confirmed by reading source, and where marked **run**, by compiling and running a test against `distr/flecs.c`.

## Deferred operations

| Where                                                                       | Says                                               | Actually                                                                                                                                                                                                |
| --------------------------------------------------------------------------- | -------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `docs/Systems.md:1085`, `docs/Queries.md:511`, `docs/DesignWithFlecs.md:87` | operations in systems are "automatically deferred" | Only operations through a **stage-bound handle** are queued. The world has no deferred mode in 4.2; a world-bound handle inside a system aborts. `docs/Manual.md:319-340` is the accurate text. **run** |
| `docs/MigrationGuide.md`                                                    | (silent)                                           | Covers only v3 → v4. Nothing on removal of `defer_begin/end`, `entity::mut`, `SlotOf`, `Override`, `scoped_world`.                                                                                      |
| `docs/DesignWithFlecs.md:82`                                                | marking terms `in` reduces sync points             | Sync points come from `.write<T>()`/`.read<T>()` declarations. `const` on ordinary terms does not change them (`src/addons/pipeline/pipeline.c:158-229`). **run**                                       |

## Systems and pipeline

| Where                                                                      | Says                                                    | Actually                                                                                                                                 |
| -------------------------------------------------------------------------- | ------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------- |
| `docs/Quickstart.md:1967`, `docs/DesignWithFlecs.md:110`                   | systems in a phase run in declaration order, guaranteed | They run in entity-id order; a recycled id breaks declaration order. `docs/Systems.md:671` is correct. **run**                           |
| `docs/Systems.md:755-763`, `docs/Quickstart.md`, `docs/DesignWithFlecs.md` | phase list ends at `OnStore`                            | `flecs::PreFrame` (before `OnLoad`) and `flecs::PostFrame` (after `OnStore`) also exist. **run**                                         |
| (undocumented)                                                             |                                                         | A custom phase with `depends_on(flecs::OnUpdate)` ties with `OnValidate` and interleaves with it by system id. **run**                   |
| (undocumented)                                                             |                                                         | Creating an entity in a `multi_threaded` system aborts: "cannot create entities in multithreaded mode" (`src/entity.c:107-124`). **run** |
| (undocumented)                                                             |                                                         | Interval/rate timers are advanced by `PreFrame` systems of the builtin pipeline; they do not tick under `run_pipeline` alone. **run**    |
| `examples/cpp/systems/target_fps` comment                                  |                                                         | The frame sleep only happens when `progress()` is called with delta 0 (`src/addons/frame.c:63-66`).                                      |

## Hierarchies and prefabs

| Where                                                                                                  | Says                                                   | Actually                                                                                                                                                        |
| ------------------------------------------------------------------------------------------------------ | ------------------------------------------------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `docs/HierarchiesManual.md:661-666, 765-768`                                                           | `parent.get<Position>()` on a `flecs::Parent`          | Does not compile; `flecs::Parent` is a plain struct `{ entity_t value; }`. Use `world.entity(p.value).get<T>()`. **run**                                        |
| `docs/HierarchiesManual.md:471-493`                                                                    | `group_by(flecs::ParentDepth)` iterates breadth-first  | Groups are unordered by default. Needs `.query_flags(EcsQueryGroupByOrdered)` or a per-depth `set_group` loop. **run**                                          |
| `docs/HierarchiesManual.md:355`                                                                        | a parent can have both `ChildOf` and `Parent` children | True for ordinary entities. A **prefab** with mixed children instantiates only the `Parent` ones (`src/addons/prefab/instantiate.c:428-444`). **run**           |
| `docs/HierarchiesManual.md:422`                                                                        | `Or`/`Not` "do not yet work" with `Parent` hierarchies | They fail silently: `Position, !(ChildOf, root)` returned a `Parent`-storage child of `root`. **run**                                                           |
| `docs/PrefabsManual.md:481`                                                                            | `inst.target_for<Defense>()`                           | Does not compile; needs the relationship: `target_for<Defense>(flecs::IsA)`. **run**                                                                            |
| `docs/PrefabsManual.md:897`                                                                            | instance children never inherit from prefab children   | True for `ChildOf` prefab trees only. `Parent`-storage instance children have `(IsA, prefab_child)`. **run**                                                    |
| `docs/PrefabsManual.md:226-230, 277-281`                                                               | comments "Only match prefab entities"                  | Those variants match prefabs and regular entities. **run**                                                                                                      |
| `examples/cpp/entities/prefab`, `examples/cpp/prefabs/basics`, `examples/cpp/prefabs/variant` comments | components are shared with instances by default        | v3 wording. Default is copy (`include/flecs/private/api_flags.h:112-114`). **run**                                                                              |
| `examples/cpp/entities/parent_hierarchy` comment                                                       | says it uses the `ChildOf` relationship                | No `ChildOf` pair is stored; `has(ChildOf, parent)` is emulated. **run**                                                                                        |
| (undocumented)                                                                                         |                                                        | Adding or removing children of a `Parent`-storage prefab after first instantiation aborts in debug builds (`src/addons/prefab/tree_spawner.c:166-196`). **run** |

## Components and traits

| Where                             | Says                                                    | Actually                                                                                                                              |
| --------------------------------- | ------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------- |
| `docs/ComponentTraits.md:276`     | `Panic` is the default `OnDelete` policy for components | Default is `Remove`; `Panic` is only set on the `flecs` module root (`src/bootstrap.c:743`). **run**                                  |
| `docs/ComponentTraits.md:679-682` | `Optional`/`Or` "not yet supported" for `DontFragment`  | They are accepted and return wrong results without error. **run**                                                                     |
| `docs/ComponentTraits.md:12-14`   | toggling avoids moving the entity                       | The first toggle on an entity adds `TOGGLE                                                                                            | T` to its type: one table move (`src/entity.c:2064`). **run** |
| `docs/EntitiesComponents.md:17`   | 32 bits of the id are used for liveliness               | The generation is 16 bits (`include/flecs/private/api_defines.h:333-335`).                                                            |
| `docs/Queries.md:3844`            | component inheritance is mostly for tags                | In 4.2 a derived component also satisfies `get<Base>()` and `query<Base>()` with data. **run**                                        |
| (undocumented)                    |                                                         | A component with an `on_replace` hook cannot be used with `ensure`, `get_mut` or `emplace` (`src/entity.c:1660, 1739, 1771`). **run** |
| (undocumented)                    |                                                         | `OneOf`, `Relationship`, `Target`, `Final` and singleton-uniqueness checks are compiled only in debug builds.                         |

## Queries

| Where                       | Says                                                       | Actually                                                                                                                          |
| --------------------------- | ---------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------- |
| `docs/Queries.md:3663`      | groups are sorted by group id                              | Unordered unless `EcsQueryGroupByOrdered`. **run**                                                                                |
| `docs/Queries.md:93-134`    | `QueryCacheAll` needs only cacheable terms                 | It also fails for `order_by` and for any `ChildOf` pair or traversal term, singleton/fixed-source terms, and `CanToggle`. **run** |
| `docs/Queries.md:158, 172`  | `ecs_delete_empty_tables(world, 0, 0, 10, 0, 0)`           | 4.2 signature takes a descriptor struct (`include/flecs.h:2418-2471`).                                                            |
| `docs/Queries.md:138-194`   | "empty archetype optimization" via table empty/fill events | Those events do not exist in 4.2; caches keep empty tables and skip them when iterating.                                          |
| `docs/Queries.md:3220-3282` | member-value queries                                       | Work only when built with `FLECS_CREATE_MEMBER_ENTITIES`. **run**                                                                 |
| `docs/Queries.md:2557`      | refers to a "performance & rematching" section             | The section was removed.                                                                                                          |
| (undocumented)              |                                                            | An anonymous cached query is not freed by the C++ handle's destructor; call `destruct()`. **run**                                 |

## Statistics

| Where               | Says                               | Actually                                                   |
| ------------------- | ---------------------------------- | ---------------------------------------------------------- |
| (common assumption) | `world.get<flecs::WorldSummary>()` | Asserts; it lives on `world.entity(flecs::World)`. **run** |
