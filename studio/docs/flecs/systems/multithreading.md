# Multithreading

Start single-threaded. None of the first-party example games use multithreaded systems. Add threads when a profile shows specific wide systems dominating the frame.

## How it works

```cpp
world.set_threads(4);                                 // 4 stages: main thread + 3 workers

world.system<Position, const Velocity>("Move")
    .multi_threaded()                                 // opt in per system
    .each([](Position& p, const Velocity& v) { p.x += v.x; });
```

- A system runs in parallel only if it is marked `multi_threaded()` **and** the world has threads. All other systems run on the main thread.
- Every worker runs the same system over a slice of **each matched table**: with 4 threads, each gets a quarter of each table's rows. There is no size threshold; a 10-row table is split too.
- Because the split is per table, fragmentation defeats it: tables of one entity all go to worker 0.
- Each switch between a multithreaded and a single-threaded system in the schedule forces a merge. Group multithreaded systems together in a phase.
- Queued commands go to the worker's own stage and are merged later on the main thread. Observers and hooks therefore always run on the main thread.

## Safe inside a `multi_threaded` system

- Reading and writing the fields of the rows it is given.
- Reading components that no system in the same schedule segment writes.
- Queueing structural changes on existing entities through the iterator's entity or `other.stage(it)`.

## Not safe or not allowed

- **Creating entities.** `it.stage().entity()` aborts with "cannot create entities in multithreaded mode". Record the request (set a component on the iterated entity, or write to a per-thread buffer) and spawn from a single-threaded system.
- **Reading or writing another entity's component that this or a parallel system writes.** `other.get<T>()`, `get_mut`, and in-place `set`/`assign` are unsynchronised. This includes "apply damage to my target".
- **Writing a singleton** or any captured shared state. A non-const singleton term in a multithreaded system is a data race.
- **`push_back` into a shared event buffer.**
- Creating cached queries, registering components, systems or observers. First use of an unregistered component type counts as registration: register everything at startup.
- Using `e.stage()` with no argument (that is stage 0, the main thread's). Always `e.stage(it)`.
- Combining with `immediate()`.

## Shapes that parallelise well

Wide, independent, per-entity transforms where each entity reads only itself (plus read-only shared data) and writes only itself:

- integrate movement, animation pose evaluation, particle emitters updating their own pools
- per-entity steering from a read-only spatial index built earlier in the frame
- computing per-entity results into the entity's own "output" component (`DesiredVelocity`, `PendingDamage`, `WantsSpawn`) for a later single-threaded system to act on

The general pattern for anything that affects other entities: the parallel system writes an intent on its own entity; a single-threaded system later gathers and applies intents.

## Per-thread output without contention

```cpp
struct PerThreadHits { std::vector<std::vector<HitEvent>> per_stage; };   // sized to world.get_stage_count()

world.system<const Projectile, const Position, const PerThreadHits>("DetectHits")
    .multi_threaded()
    .each([](flecs::iter& it, size_t, const Projectile& p, const Position& pos, const PerThreadHits& out) {
        auto& mine = const_cast<PerThreadHits&>(out).per_stage[it.stage().get_stage_id()];
        // mine.push_back(...)
    });
```

Each worker appends to its own vector; a single-threaded system concatenates them. Treat this as an advanced technique: the `const_cast` hides a write from Flecs, so correctness is yours to guarantee.

## Using an existing job system

`world.set_task_threads(n)` makes Flecs obtain its workers through the OS API's task callbacks (`ecs_os_api.task_new_` / `task_join_`) instead of owning threads. It creates and joins `n-1` tasks on every `progress()` call, each running the worker loop for the whole frame. It is a way to borrow threads from a pool, not a per-job integration, and the default callbacks simply create OS threads. Install custom callbacks with `ecs_os_set_api()` before creating the world.

## Before enabling threads

1. Every component, system, observer and query is created at startup.
2. Systems declare what they read as `const`, and take singletons as terms.
3. No system reaches into other entities' mutable data without going through an intent or event.
4. No global or static mutable state in callbacks.
5. The hot systems match few, large tables.
6. Test with a debug build of Flecs: most violations are asserts that vanish in release builds.
