# Rules

The short list. Each rule links to its reasoning. Apply all of them unless a measurement or a stated requirement justifies an exception; when you make an exception, say so in a comment.

"Never" rules marked **(breaks)** cause aborts, wrong results or corruption. The rest are design rules.

## Setup

1. **Target Flecs 4.2 API.** Do not write `world.defer_begin/defer_end/defer`, `e.mut()`, `.singleton()`, `flecs::SlotOf`, `flecs::Override`, `flecs::Union`, `world.scope<T>().entity()`, `q.iter(lambda)`, or pointer-returning `get<T>()`. → [reference/stale-api.md](reference/stale-api.md)
2. **Develop against a debug build of Flecs.** Nearly every mistake below is an assert that disappears with `NDEBUG`. → [architecture/tooling.md](architecture/tooling.md)
3. **Register everything at startup, in modules, before creating entities**: components with their traits, relationships, observers, systems, stored queries. Traits cannot be changed after first use **(breaks)**. → [architecture/modules.md](architecture/modules.md)

## Components

4. **Small, single-purpose components.** Split static tuning data from per-instance state. → [components/design.md](components/design.md)
5. **Static data lives on the prefab, marked `(OnInstantiate, Inherit)`, and is read as `const`.** Writing through a mutable reference to an inherited component changes the prefab **(breaks)**. → [schema/prefabs.md](schema/prefabs.md)
6. **Remember the prefab default is copy**, not share.
7. **No pointers or references to component storage inside components or across structural changes** **(breaks)**. Store entity ids; use `flecs::ref<T>` for repeated access. → [mental-model.md](mental-model.md)
8. **No raw owning pointers, no external-system objects, no stage handles in components.** Use RAII types, ids/handles, and world-bound ids.
9. **Check stored entity ids with `is_alive()` before use.** Flecs does not clean them up.
10. **Global state is a singleton with the `Singleton` trait**, taken as a system term. `world.set<T>()` alone does not make queries match it.
11. **A flag that flips often is a field or a `CanToggle` component, not an added/removed tag.**
12. **`get<T>()` asserts when the component is missing.** Use `try_get<T>()` when absence is possible.
13. **Use `set`/`assign`/`modified` when observers or change detection must notice a write.** Writes through `T&`, `get_mut`, `ensure` are silent.

## Links between entities

14. **Default link = entity id in a component.** Use a relationship only when something needs reverse lookup, table-level selection by target, or automatic cleanup. → [schema/choosing-a-link.md](schema/choosing-a-link.md)
15. **Targets of a fragmenting relationship must be few and long-lived** (teams, slots, states, definitions). If the target is a runtime gameplay entity, mark the relationship `DontFragment` or use a field.
16. **`Exclusive` on every single-target relationship.** Decide the `OnDeleteTarget` policy for each relationship.
17. **Never use `optional()` or `or_()` on `DontFragment` ids** **(breaks: silently wrong results)**. Do not keep hot-loop data in `DontFragment`/`Sparse` components. → [components/traits.md](components/traits.md)
18. **Hierarchies: `ChildOf` for a few parents with many children; `flecs::Parent` for many parents with few children.** → [schema/hierarchies.md](schema/hierarchies.md)
19. **Prefab children use `flecs::Parent`.** Never mix `ChildOf` and `Parent` children in one prefab **(breaks: `ChildOf` children are dropped)**. Never change a `Parent`-storage prefab's children after first instantiation **(breaks)**.
20. **Reach prefab parts with `inst.target(PrefabChild)`**, cached at spawn when used every frame. Instance children of `Parent`-storage prefabs have no names.
21. **Never use `!(ChildOf, x)` or `||` on `ChildOf` terms when `Parent`-storage children may be involved** **(breaks: silently wrong results)**.
22. **Spatial questions are answered by a spatial structure in a singleton**, not by relationships or nested queries.
23. **Do not delete a prefab that has instances**; they lose inherited components.

## Systems

24. **One job per system; all data it touches declared as terms; `const` on everything it only reads.** → [systems/writing-systems.md](systems/writing-systems.md)
25. **Select with terms (`with`, `without`, state pairs), not with `has()` checks inside the loop.**
26. **Inside systems and observers, mutate structure only through iterator-provided handles or `x.stage(it)`; create entities with `it.stage().entity()`.** A world-bound handle aborts **(breaks)**. → [systems/commands-and-staging.md](systems/commands-and-staging.md)
27. **Assume queued changes become visible at end of frame.** Phase boundaries are not merges. If a later system must see a spawn/add/delete this frame, declare `.write<T>()` on the producer.
28. **An entity deleted this frame still exists until the merge; an entity spawned this frame is empty until the merge.** Write systems that tolerate both.
29. **Create queries once and store them.** Standalone queries are uncached unless `.cached()` or named. Never create a cached query in a system **(breaks)** or per frame (leaks unless `destruct()`ed). → [systems/queries.md](systems/queries.md)
30. **Cross-entity effects go through an event buffer or an intent component**, not direct writes to another entity's data.
31. **Ordering between features is a phase difference.** Do not rely on registration order across modules; do not create or delete entities before all systems are registered. Avoid custom phases that `depends_on` a builtin phase other than `OnStore`. → [systems/pipeline.md](systems/pipeline.md)
32. **Fixed timestep = accumulator + `run_pipeline` on a dedicated pipeline**, never `.interval()`. Use `delta_system_time()` in interval/rate systems.

## Events and reactions

33. **High-volume events are entries in a per-frame buffer singleton.** Never an entity per event; never add/remove a component just to fire an observer. → [systems/observers-and-events.md](systems/observers-and-events.md)
34. **Observers are for lifecycle, index maintenance and rare events.** No gameplay chains through observers; never depend on observer order or on event order between entities.
35. **External resources: spec component → observer creates handle → `on_remove`/`OnRemove` releases it.** The external system must outlive the world. → [architecture/integration.md](architecture/integration.md)
36. **There is no entity-deleted event.** Observe `OnRemove` of a component.

## Threads

37. **Single-threaded until a profile says otherwise.** In `multi_threaded` systems: no entity creation **(breaks)**, no writes to singletons or other entities, no shared buffers, always `e.stage(it)`. → [systems/multithreading.md](systems/multithreading.md)

## Process

38. **Decide by the four questions** (how many, how often it changes structurally, read with what, selected by what) and say which answer drove each schema choice. → [design-process.md](design-process.md)
39. **Measure schemas, not just frame time**: entities per table of hot queries, table churn, merge time. → [architecture/tooling.md](architecture/tooling.md#measuring-a-schema)
40. **When copying from any Flecs example or doc, check it against [reference/stale-api.md](reference/stale-api.md) and [reference/doc-errata.md](reference/doc-errata.md).**
