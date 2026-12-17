# Writing systems

A system is a cached query plus a callback, run by the pipeline every frame. This file covers how to write one well. Related: structural changes inside systems ([commands-and-staging.md](commands-and-staging.md)), ordering ([pipeline.md](pipeline.md)), query features ([queries.md](queries.md)).

## Anatomy

```cpp
world.system<Position, const Velocity>("Move")      // name it: it shows in tools and logs
    .kind(flecs::OnUpdate)                          // phase; OnUpdate is the default
    .each([](flecs::iter& it, size_t row, Position& p, const Velocity& v) {
        p.x += v.x * it.delta_time();
        p.y += v.y * it.delta_time();
    });
```

Three `each` shapes, pick the smallest that works:

```cpp
.each([](Position& p, const Velocity& v) { })                             // data only
.each([](flecs::entity e, Position& p, const Velocity& v) { })            // need the entity
.each([](flecs::iter& it, size_t row, Position& p, const Velocity& v) { })  // need delta_time, stage, world
```

`run` gives table-level control; use it when work can be hoisted out of the per-entity loop:

```cpp
world.system<Position, const Velocity>("Move")
    .run([](flecs::iter& it) {
        while (it.next()) {                           // once per matched table
            auto p = it.field<Position>(0);           // field index = term index, zero-based
            auto v = it.field<const Velocity>(1);
            float dt = it.delta_time();
            for (auto i : it) { p[i].x += v[i].x * dt; }
        }
    });
```

The systems manual states there is no significant performance difference between the two; both can be vectorised. Default to `each`.

## Rules for a good system

1. **One job.** A system that moves, collides and applies damage should be three systems. Small systems are easier to order, disable, test and reuse. The design notes say "It is better to start with something that works, and refine it afterwards"; splitting later is cheap because systems are decoupled.

2. **Declare the data it reads as terms.** Everything the callback touches should appear in the signature: its own components, singletons (as terms, not `world.get` inside the loop), and tags it filters on. The signature is then the system's documentation, and Flecs can skip it entirely when nothing matches.

3. **`const` everything it only reads.** `const T` marks the term read-only. This is what keeps change detection meaningful (a non-const term marks whole tables changed every time the system runs), it is required for inherited components, and it is the only thing that tells a reader what the system writes.

4. **Select with terms, do not branch in the loop.** Prefer `.with<Enemy>()`, `.without<Stunned>()`, `.with(AiState::Chase)` over `if (!e.has<Enemy>()) return;`. Table-level selection costs nothing per entity; a `has` check is a lookup per entity.

5. **Write its own entities' fields; queue everything else.** Writing through the `T&` it was given is immediate and free. Adding, removing, creating and deleting are queued. Writing to _other_ entities' components needs care: see below.

6. **No per-entity lookups in the hot path if a term can provide the data.** `e.get<T>()` is a random access, 10x+ slower than a field. `world.lookup("name")` is a string hash. If the same other-entity component is needed every frame, hold a `flecs::ref<T>` or redesign so the data is on the iterated entity.

7. **Create queries once.** A system that needs a second query creates it at registration and captures it. Never build a cached query inside a callback (it aborts) and do not build uncached ones per entity.

8. **No hidden state.** Static variables, globals and captured mutable state make the system order-dependent and unsafe to thread. State belongs in components or singletons.

9. **Give it a phase deliberately.** If it must run after another system's results are visible, that is a phase decision, and possibly a `.write<T>()` annotation. See [pipeline.md](pipeline.md).

## Terms beyond the template arguments

```cpp
world.system<Position, const Velocity>("MoveEnemies")
    .with<Enemy>()                      // must have, no data needed
    .without<Frozen>()                  // must not have
    .with(AiState::Chase)               // enum state
    .with<Team>(Red)                    // pair
    .each([](Position& p, const Velocity& v) { });

world.system<Health, const Armor*>("Damage")      // pointer = optional; nullptr when absent
    .each([](Health& h, const Armor* a) { });

world.system<Timer>("Tick").each([](Timer& t) { });   // empty types (tags) go in .with<>(), not the template list
```

Optional terms let one system handle entities with and without a capability. A system with many optional terms is doing several jobs; split it.

## Singletons in systems

```cpp
world.system<Position, const Velocity, const GameClock, DamageEvents>("Sim")
    .each([](Position& p, const Velocity& v, const GameClock& clock, DamageEvents& out) { });
```

The component must have the `Singleton` trait (see [../components/design.md](../components/design.md)). A system whose terms are all singletons runs once per frame:

```cpp
world.system<DamageEvents>("ClearEvents").each([](DamageEvents& ev) { ev.items.clear(); });
```

A system with no terms at all is a task; use `run` and do not call `it.next()`:

```cpp
world.system("Housekeeping").run([](flecs::iter& it) { /* once per frame */ });
```

## Touching other entities

The entity being iterated is yours. Others are not automatically safe.

| Need                                      | Do                                                                                                                       |
| ----------------------------------------- | ------------------------------------------------------------------------------------------------------------------------ |
| Read another entity's component           | `other.try_get<T>()` after `is_alive()`; fine single-threaded. Costs a lookup.                                           |
| Write another entity's existing component | single-threaded only: `other.try_get_mut<T>()` and write. Better: push an event to a buffer and let one system apply it. |
| Add, remove, delete on another entity     | `other.stage(it).add<T>()`, `.remove<T>()`, `.destruct()`                                                                |
| Create an entity                          | `it.stage().entity()` (or `e.world().entity()` from an `each` entity)                                                    |

A handle that came from the iterator (`each`'s entity argument, `it.entity(row)`) queues commands. A handle from anywhere else (a component field, a lambda capture, another query) is bound to the real world and **aborts** if used for a structural change inside a system. Convert it with `.stage(it)`. Full rules: [commands-and-staging.md](commands-and-staging.md).

```cpp
world.system<const Projectile, const Position>("Hit")
    .each([](flecs::iter& it, size_t row, const Projectile& proj, const Position& p) {
        flecs::entity victim = it.world().entity(proj.target);
        if (!proj.target || !victim.is_alive()) { it.entity(row).destruct(); return; }
        // ...
        victim.stage(it).add<Hit>();        // stored handle: needs .stage(it)
        it.entity(row).destruct();          // iterator handle: queued automatically
    });
```

## Nested queries

Allowed when the inner query was created up front:

```cpp
flecs::query<const Position, const Health> targets =
    world.query_builder<const Position, const Health>().cached().build();

world.system<const Position, Target>("FindTarget")
    .each([targets](flecs::iter& it, size_t, const Position& p, Target& t) {
        targets.each([&](flecs::entity cand, const Position& cp, const Health&) { /* pick nearest */ });
    });
```

This is O(outer × inner). It is fine for tens against hundreds. Beyond that, use a spatial structure ([../schema/patterns.md](../schema/patterns.md#spatial-lookups)) or stagger the work.

## Time

- `it.delta_time()`: frame delta (the value passed to `world.progress(dt)`, or measured wall time when omitted), multiplied by the world time scale.
- `it.delta_system_time()`: time since this system last ran. **Use this in systems with `.interval()` or `.rate()`**; `delta_time()` there is still one frame.
- Fixed-step simulation is a pipeline concern: [pipeline.md](pipeline.md#fixed-timestep).

## Running less often

```cpp
world.system<Ai>("Think").interval(0.25f).each(/* ... */);     // about 4 times per second
world.system<Ai>("Plan").rate(10).each(/* ... */);             // every 10th frame
```

An interval system still processes all its entities in the same frame. To spread per-entity cost across frames, stagger inside the system:

```cpp
world.system<Ai, const Position>("Think")
    .each([](flecs::iter& it, size_t row, Ai& ai, const Position&) {
        int64_t frame = it.world().get_info()->frame_count_total;
        if ((int64_t(it.entity(row).id()) + frame) % 4) return;     // each entity thinks every 4th frame
        // expensive thinking
    });
```

Intervals fire at most once per frame and do not catch up after a long frame; they are for coarse cadence, not for physics.

## Systems that should not run every frame

- **Startup**: `.kind(flecs::OnStart)` runs once in the first `progress()`. It is a normal system: create entities through `it.stage()`.
- **On demand**: `.kind(0)` keeps the system out of the pipeline; call `sys.run()` yourself. To pass a delta time the handle must be `const flecs::system` (`sys.run(dt)` on a non-const handle does not compile).
- **Conditional**: add a term that only matches when it should run (a game state pair, a marker tag), or `sys.disable()` / `sys.enable()`.

A system whose query matches nothing is dormant and costs nothing, so importing modules with unused systems is free.

## Do not

- Do not write `world.defer_begin()`, `world.defer_end()`, `world.defer(...)`, `e.mut(it)`. They do not exist in 4.2.
- Do not use `it.world()` to create or structurally change entities in a normal system. Use `it.stage()`.
- Do not hold a `T&` from one entity while making calls that add, remove, create or delete.
- Do not expect an entity you just spawned, or a component you just added, to be visible to a later system in the same frame unless you arranged a sync point.
- Do not rely on `OnSet` observers noticing writes made through a system's `T&`. They do not fire.
- Do not sort or look up by name per frame what could be resolved once at startup.

## Template for a new system

Before writing the callback, write this comment and make sure every line has an answer:

```cpp
// Purpose:   <one sentence, one job>
// Reads:     <const terms, singletons>
// Writes:    <non-const terms>
// Selects:   <with / without / state terms>
// Structure: <adds/removes/creates/deletes what; does anything later this frame need to see it?>
// Phase:     <which, and after what must it run>
// Frequency: <every frame / interval / staggered>
```
