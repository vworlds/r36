# Structural changes inside systems: stages and merges

Flecs 4.2 changed this model. Most older material, and parts of the 4.2 docs, describe the previous one. The rule now, from the manual: "Pass an explicit stage to enqueue ECS operations. Pass the world to execute operations immediately. The world has no deferred mode, and stages always enqueue operations."

## The model

- While the pipeline runs systems, the world is **read-only for structure**. Tables being iterated are locked.
- Each thread has a **stage**: a command queue. Operations through a stage handle are recorded and applied later at a **merge**.
- **The handle decides.** A `flecs::entity` or `flecs::world` is bound either to the real world (executes now) or to a stage (queues). Where the code runs does not matter.

Which handles are which, inside a system or observer:

| Handle                                                                                 | Bound to   | Structural change through it          |
| -------------------------------------------------------------------------------------- | ---------- | ------------------------------------- |
| entity argument of `each`, `it.entity(row)`                                            | stage      | queued                                |
| `it.stage()`                                                                           | stage      | queued                                |
| `e.world()` where `e` came from the iterator                                           | stage      | queued                                |
| `it.world()`                                                                           | real world | **aborts** (debug) in a normal system |
| entity stored in a component, captured in a lambda, or returned by a world-bound query | real world | **aborts** (debug) in a normal system |
| `other.stage(it)`, `other.stage(e)`                                                    | stage      | queued                                |

In a release build the asserts are compiled out and the same mistakes corrupt memory instead. Develop with a debug build of Flecs.

## What each operation does through a stage handle

| Operation                                              | Visible immediately?                                             | At merge                                      |
| ------------------------------------------------------ | ---------------------------------------------------------------- | --------------------------------------------- |
| `add`, `remove`, `child_of`, adding or changing a pair | no                                                               | applied                                       |
| `set(T{})` when the entity does **not** have `T`       | no (`has<T>()` is still false)                                   | component added with the value; `OnSet` fires |
| `set(T{})` / `assign(T{})` when the entity **has** `T` | **yes, the value is written in place**                           | only the `OnSet` notification fires           |
| `ensure<T>()` when `T` is absent                       | returns temporary storage                                        | moved onto the entity                         |
| `get_mut<T>()`, `try_get_mut<T>()`, a system's `T&`    | direct write, no command, no event                               | nothing                                       |
| `destruct()`, `clear()`                                | no; the entity is still alive                                    | deleted; later commands for it are discarded  |
| `it.stage().entity()`                                  | the id exists and `is_alive()` is true, but it has no components | components arrive                             |
| `enable()`, `disable()`, `emplace`, `enqueue<Event>()` | no                                                               | applied                                       |

Consequences to design around:

- **An entity deleted this frame still exists until the merge.** Later systems in the same segment will see it. Make them robust (`if (health.value <= 0) return;`), and clear your own stored handle to it.
- **An entity spawned this frame is empty until the merge.** You can keep its id (store it in a component, set a `Parent`), but you cannot read its components back.
- **A component added this frame cannot be read back** until the merge, even by the system that added it.
- All commands for one entity are batched into a single table move at the merge. Queue as many `set`s on a new entity as you like; it moves once.

## When merges happen

**By default, once per frame, at the end.** Phase boundaries are not merge points.

So without further action, an entity spawned in `OnUpdate` is first seen by a `PostUpdate` system on the _next_ frame. Often that one-frame delay is fine. When it is not, tell the pipeline what a system queues:

```cpp
world.system<const Spawner>("Spawn")
    .write<Position>()                     // "I queue commands that add or set Position"
    .each([](flecs::iter& it, size_t, const Spawner& s) {
        it.stage().entity().set(Position{0, 0});
    });

world.system<Position>("UseNewEntities").kind(flecs::PostUpdate).each(/* sees them this frame */);
```

How the pipeline decides, in schedule order:

- A system declaring `.write<T>()` marks `T` as "possibly queued".
- The next system that has `T` as a term (const or not), or declares `.read<T>()`, gets a merge inserted before it.
- A system that does not mention `T` causes no merge.
- `.write(flecs::Wildcard)` declares "I queue deletes or arbitrary changes": the next system with any matching term merges.
- Merges are also forced before and after an `immediate` system and whenever the schedule switches between multithreaded and single-threaded systems.

`const` versus non-const on ordinary terms does **not** affect merge insertion. Only `.write<T>()` / `.read<T>()` declarations do (and explicitly `out`/`inout` terms on singletons). The official design notes overstate this.

To see the schedule with its merges, call `flecs::log::set_level(1)` before running; it prints each segment and `merge` line.

Each merge is single-threaded work on the main thread where the table moves, hooks and observers actually run. Add `.write<>()` annotations where same-frame visibility matters, not everywhere.

## Patterns

**Spawn and initialise.** Set everything on the new entity in one chain; it all lands together.

```cpp
it.stage().entity()
    .is_a(bullet_prefab)
    .set(Position{p.x, p.y})
    .set(Velocity{dir.x * 40, dir.y * 40})
    .child_of(bullets_bucket.id());
```

**Delete the iterated entity.** `it.entity(row).destruct();` or `e.destruct();`.

**Mutate an entity whose handle is stored in a component.**

```cpp
struct Link { flecs::entity_view other; };       // entity_view cannot mutate: forgetting .stage() won't compile

world.system<const Link>("Unlink").each([](flecs::iter& it, size_t, const Link& l) {
    if (l.other.is_alive()) l.other.stage(it).destruct();
});
```

**Change a query's results while iterating it, outside a system.**

```cpp
flecs::world stage = world.get_stage(0);
q.iter(stage).each([](flecs::entity e, Position&) { e.add<Frozen>(); });   // e is stage-bound
stage.merge();
```

A plain `q.each(...)` on the world followed by `e.add<T>()` aborts with `LOCKED_STORAGE`.

**Need the result of a structural change within the same system.** Usually a design smell: split into two systems with a `.write<>()` between them, or keep the information in a local variable. As a last resort use an `immediate` system.

## `immediate` systems

```cpp
world.system<const Plate>("Assign").immediate().each([&](flecs::iter& it, size_t row, const Plate&) {
    flecs::entity waiter = free_waiters.first();          // world-bound handle
    if (!waiter) return;
    waiter.remove<Free>();                                // applied now: the next row sees it
    it.entity(row).add<AssignedTo>(waiter);               // the iterated entity must stay queued
});
```

- The world is writable while it runs. Operations through `it.world()` or world-bound handles apply now; operations through `it.stage()` and iterator entities stay queued.
- Always single-threaded, and forces a merge before and after.
- **Never move the entity being iterated, or any entity in the table being iterated, immediately.** The C++ API does not assert on this; it is undefined behaviour.
- `defer_suspend` / `defer_resume` no longer exist; the world/stage split replaces them.

Use it only for allocation-style logic where each row must see the previous row's decision.

## Observers and merges

Observers and hooks triggered by queued operations run **at the merge**, on the main thread, not when the system made the call. Inside an observer, the entity argument is again a stage handle: changes it makes are applied right after the operation that triggered it. See [observers-and-events.md](observers-and-events.md).

## Never

- Never store a stage-bound handle (in a component, a container, a global). Store `e.id()` or a `flecs::entity_view`.
- Never write `world.defer_begin()`, `defer_end()`, `defer(fn)`, `defer_suspend()`, `is_deferred()`, or `e.mut(...)`. None exist in 4.2. The replacements are `world.get_stage(0)` + `stage.merge()` and `e.stage(...)`.
- Never create entities through `it.world()` in a normal system.
- Never assume phases imply merges.
