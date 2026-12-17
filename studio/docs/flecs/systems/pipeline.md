# Pipeline: phases, ordering, fixed timestep, timers

## Phases

`world.progress(dt)` runs the builtin pipeline. Systems are ordered by phase, then within a phase by system entity id.

Actual order (the docs omit the first and last):

```
OnStart (first frame only)
PreFrame → OnLoad → PostLoad → PreUpdate → OnUpdate → OnValidate → PostUpdate → PreStore → OnStore → PostFrame
```

The phases are only tags. The conventions from the design notes:

| Phase                   | Convention                                                                 |
| ----------------------- | -------------------------------------------------------------------------- |
| `OnLoad`                | bring data into the ECS: input, network receive                            |
| `PostLoad`              | turn raw input into actions and intents                                    |
| `PreUpdate`             | prepare the frame: clear buffers, rebuild indexes, clean up last frame     |
| `OnUpdate`              | gameplay (default phase)                                                   |
| `OnValidate`            | check the result of gameplay: collision detection                          |
| `PostUpdate`            | apply corrections and consequences: collision response, damage application |
| `PreStore`              | prepare for rendering: transform propagation, culling, extraction          |
| `OnStore`               | render, network send                                                       |
| `PreFrame`, `PostFrame` | used by Flecs itself (timers, stats, REST). Usable, undocumented.          |

A reasonable mapping for a game:

| Phase        | Systems                                                |
| ------------ | ------------------------------------------------------ |
| `OnLoad`     | sample input, receive network                          |
| `PostLoad`   | input → `PlayerIntent`; clear per-frame event buffers  |
| `PreUpdate`  | build spatial index; AI thinking → intents and targets |
| `OnUpdate`   | movement, abilities, spawning, timers                  |
| `OnValidate` | collision and hit detection → events                   |
| `PostUpdate` | apply damage events, deaths, state transitions         |
| `PreStore`   | transform propagation, animation, render extraction    |
| `OnStore`    | submit to renderer, send network                       |

This is a starting point, not a Flecs requirement. No first-party game uses custom phases or pipelines; they use the builtin phases and mostly `OnUpdate`.

## Ordering inside a phase

Within a phase, systems run in **entity id order**, which normally equals creation order. It is not guaranteed: if entities were deleted before a system is created, the system can receive a recycled, lower id and run earlier than expected. (The systems manual says this; the quickstart's "guaranteed declaration order" is wrong.)

Rules:

- **Register all modules and systems before creating or deleting any gameplay entities.** Then creation order is execution order.
- **A real ordering requirement between two features is a phase difference.** Do not rely on which file registered first.
- Within one module, relying on declaration order for a small pipeline of steps is normal practice and what the first-party games do.
- Between modules: systems of a module imported earlier run earlier within the same phase. Import a dependency at the top of your module constructor if its systems must run first.
- The design notes are explicit that ordering control exists at the module and phase level, "never at the individual system level". Do not use `depends_on` between systems.

## Custom phases

```cpp
flecs::entity Physics = world.entity("Physics").add(flecs::Phase).depends_on(flecs::OnUpdate);
world.system<Position, const Velocity>("Integrate").kind(Physics).each(/* ... */);
```

**Gotcha.** The pipeline sorts phases by dependency depth. A custom phase that `depends_on(flecs::OnUpdate)` has the _same depth_ as `OnValidate`, so its systems interleave with `OnValidate` systems by id instead of running strictly between `OnUpdate` and `OnValidate`. A custom phase is only cleanly "between" two builtin phases if nothing uses the builtin phase it ties with.

Options that behave predictably:

- Use the next builtin phase instead of inventing one. Eight are usually enough.
- `depends_on(flecs::OnStore)` for an end-of-frame cleanup phase (ties only with `PostFrame`).
- Define a complete chain of your own phases and use none of the builtin ones.

Disabling a phase entity (`Physics.disable()`) disables all its systems. Disabling a module entity disables everything in the module.

## Merges are not phases

Queued structural changes are applied once at the end of the frame unless systems declare `.write<T>()`. Moving a system to a later phase does not make it see entities spawned earlier in the same frame. See [commands-and-staging.md](commands-and-staging.md#when-merges-happen).

## Fixed timestep

Options, from simplest:

1. **Constant delta**: `world.progress(1.0f / 60.0f)` every frame. Deterministic step; the caller paces the loop. Good for simple games and servers.
2. **Measured delta with a frame cap**: `world.set_target_fps(60); world.progress();`. Flecs sleeps to hit the target; `delta_time` is measured, not constant.
3. **Accumulator plus a dedicated pipeline**: correct for physics that needs a fixed step independent of render rate.

```cpp
struct FixedTick {};     // tag that selects fixed-step systems

flecs::entity fixed = world.pipeline("FixedPipeline")
    .with(flecs::System)
    .with<FixedTick>()
    .build();

world.system<Position, const Velocity>("Integrate")
    .kind<FixedTick>()                      // not a Phase, so the builtin pipeline ignores it
    .each([](flecs::iter& it, size_t, Position& p, const Velocity& v) {
        p.x += v.x * it.delta_time();       // delta_time == the step passed to run_pipeline
    });

const float step = 1.0f / 60.0f;
float acc = 0;
while (running) {
    acc += frame_dt;
    while (acc >= step) { world.run_pipeline(fixed, step); acc -= step; }
    world.progress(frame_dt);
}
```

Facts about `run_pipeline`:

- It must be called from outside any system.
- It merges queued commands like `progress` does, and uses worker threads.
- It does not run `OnStart` systems, does not advance the frame counter, and does not advance timers.
- Systems in a custom pipeline are ordered by id unless the pipeline query adds phase ordering.

**Do not use `.interval()` as a fixed timestep.** An interval fires at most once per frame and does not catch up: a 2-second frame with a 1-second interval produces one call.

## Timers and rates

```cpp
world.system<Ai>("Think").interval(0.5f).each(/* ... */);      // roughly every 0.5 s
world.system<Ai>("Plan").rate(4).each(/* ... */);              // every 4th frame

flecs::timer half = world.timer("HalfSecond").interval(0.5f);  // shared tick source
world.system<A>("S1").tick_source(half).each(/* ... */);
world.system<B>("S2").tick_source(half).each(/* ... */);       // same frames as S1
world.system<C>("S3").rate(half, 2).each(/* ... */);           // every 2nd tick of `half`

world.timer("Once").timeout(3.0f);                             // one-shot tick source
world.randomize_timers();                                      // spread interval timers across frames
```

- Use `it.delta_system_time()` inside these systems.
- A system cannot have both its own interval and its own rate.
- Systems sharing a tick source always tick in the same frame.
- Intervals use unscaled time; `world.set_time_scale()` affects `delta_time` but not when intervals fire.
- **Timers are advanced by systems in the builtin pipeline's `PreFrame`.** An interval system in a custom pipeline driven only by `run_pipeline` never fires, and replacing the pipeline with `set_pipeline()` on one that does not include Flecs' timer systems stops all timers.
- Per-entity timers are data, not Flecs timers: [../schema/patterns.md](../schema/patterns.md#timers-and-cooldowns).

## The main loop

```cpp
flecs::world world;
world.import<game::module>();          // all registration first
load_level(world);                     // then entities

while (world.progress()) { }           // returns false after world.quit()
```

Or with the app addon, which also wires up the explorer:

```cpp
return world.app().target_fps(60).enable_rest().enable_stats().run();
```

`world.quit()` may be called from a system (`it.world().quit()`); the current frame completes first.

## Shutdown order

When the world is destroyed: queued commands are flushed, entities are deleted (so `OnRemove` observers and `on_remove` hooks run, children before parents), then `world.atfini` callbacks run. External systems that those hooks call into (renderer, audio, physics) must outlive the `flecs::world` object.
