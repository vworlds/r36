# Observers, hooks and events

Three mechanisms react to things happening. Choosing between them, and between them and a plain system, matters more than their APIs.

## Which mechanism

| Situation                                                                              | Use                                            |
| -------------------------------------------------------------------------------------- | ---------------------------------------------- |
| Work that recurs every frame or on a cadence                                           | **system**                                     |
| High-volume gameplay events (hits, damage, pickups, sounds to play)                    | **buffer in a singleton**, drained by a system |
| A component owns an external resource that must be released                            | **`on_remove` hook** on that component         |
| Behaviour intrinsic to a component: validate, initialise, keep a derived value in sync | **hooks** (`on_add`, `on_set`)                 |
| Another module reacts to a component appearing, changing or disappearing               | **observer**                                   |
| Keep an external index in sync with a component (spatial grid, name map)               | **observer** (`OnSet` + `OnRemove`)            |
| Rare, discrete notifications to specific entities (UI click, quest trigger)            | **custom event** with `emit` / `enqueue`       |
| React to an entity starting or stopping to match a multi-component condition           | **monitor** observer                           |

The observer manual's own guidance:

- "for simple use cases, a basic event queue is always going to outperform observers"
- "if you can solve something with a system, it should probably be solved with a system ... systems are much more efficient to run, and have more predictable performance"
- "If you find yourself adding or removing components just to trigger observer events, that's a bad application for observers ... it would also be unreliable because features like command batching impact how and when events are emitted"
- Good uses: reacting to structural changes, components that are always assigned through `set`, infrequent events.

In the first-party games, observers are used only for maintaining indexes, UI events and custom events. Gameplay is in systems.

## Observers

```cpp
world.observer<const SpriteSpec>("CreateSprite")
    .event(flecs::OnSet)
    .each([](flecs::entity e, const SpriteSpec& spec) {
        e.set(SpriteHandle{ renderer::create(spec.texture) });
    });

world.observer<SpriteHandle>("DestroySprite")
    .event(flecs::OnRemove)
    .each([](SpriteHandle& h) { renderer::destroy(h.id); });
```

Events:

| Event             | Fires when                                                                                          |
| ----------------- | --------------------------------------------------------------------------------------------------- |
| `flecs::OnAdd`    | the id is actually added. If caused by `set`, the new value is **not yet visible**.                 |
| `flecs::OnSet`    | `set`, `assign`, `emplace`, `modified<T>()`. **Not** on writes through `T&`, `get_mut` or `ensure`. |
| `flecs::OnRemove` | the id is removed, the entity is deleted, or the world is destroyed                                 |
| `flecs::Monitor`  | the entity starts (`it.event() == flecs::OnAdd`) or stops (`OnRemove`) matching the whole query     |

There is no "entity deleted" event. `flecs::OnDelete` is a cleanup trait, not an event. Observe `OnRemove` of a component the entity has.

Behaviour to know:

- **Timing.** An observer runs when the operation is executed. Operations queued by systems execute at the merge, so their observers run **at the merge, on the main thread**, after the system has returned and possibly after later systems in the same segment have run.
- **Order is undefined** between observers matching the same event, and between different entities. `OnAdd`/`OnRemove` for one entity may arrive in a different order than issued, because commands are batched into one table move. `OnSet` order and custom event order are preserved.
- **Batching.** If a system queues `set(A{1})` then `set(A{3})` on one entity, `OnSet` fires twice and both times sees 3.
- **Multi-term observers** fire when any term's event occurs and the entity matches all terms. They evaluate a query on each trigger, so they cost more than single-term observers. A term added with `.filter()` must match but never triggers.
- **Singleton or fixed-source terms** in an observer: an event on that source invokes the observer for every matching entity. Add `.filter()` to such terms unless that is intended.
- **Inside the callback**, the entity argument is a stage handle. `e.set(...)`, `e.add(...)` are queued and applied right after the triggering operation completes; they are not visible within the callback.
- **Observers should not mutate the component they observe.** Use a hook for that.
- **Inherited components.** An `OnSet` observer on an `Inherit` component fires for every instance when the prefab's value is set.
- `.yield_existing()` invokes a new observer for entities that already match.
- `Monitor` observers evaluate the query twice per event and do not fire for `DontFragment` components.
- Disabling a module entity disables its observers.

## Hooks

One per kind per component, defined with the component, cheaper than observers.

```cpp
world.component<BodyHandle>()
    .on_set([](flecs::entity e, BodyHandle& h) { /* validate or patch the assigned value */ })
    .on_remove([](flecs::entity e, BodyHandle& h) { physics::destroy_body(h.id); });
```

|                            | Hook                                                                                            | Observer                                 |
| -------------------------- | ----------------------------------------------------------------------------------------------- | ---------------------------------------- |
| Count                      | one per event per component                                                                     | any number                               |
| Scope                      | one component                                                                                   | a query: several terms, pairs, traversal |
| Tags                       | no (needs a sized component)                                                                    | yes                                      |
| May mutate the component   | yes                                                                                             | no                                       |
| Changeable after first use | no                                                                                              | yes, can be added and removed            |
| Cost                       | lower                                                                                           | higher                                   |
| Order                      | `on_add` → `OnAdd` observers → `on_set` → `OnSet` observers; `OnRemove` observers → `on_remove` |

Rule: the module that defines a component uses hooks for what the component itself guarantees; other modules use observers. The docs warn against using constructor/destructor-style type hooks for application behaviour.

## Bridging an external resource

The standard pattern has a "spec" component the game sets and a "handle" component that the bridge owns:

1. Game code does `e.set(SpriteSpec{...})`.
2. `OnSet(SpriteSpec)` creates the external object and sets `SpriteHandle` on the entity (releasing a previous one if the spec changed).
3. `OnRemove(SpriteHandle)` (or its `on_remove` hook) destroys the external object. This also runs on entity deletion and world teardown.
4. `OnRemove(SpriteSpec)` removes `SpriteHandle`.

Per-frame synchronisation (copy transforms to the renderer, read back physics results) is done by systems, not observers. A complete compile-checked version is in [../examples/skeleton.cpp](../examples/skeleton.cpp).

## Per-frame event buffers

```cpp
struct HitEvent  { flecs::entity target; flecs::entity_t source; float damage; };
struct HitEvents { std::vector<HitEvent> items; };

world.component<HitEvents>().add(flecs::Singleton);
world.set(HitEvents{});

world.system<const Projectile, const Position, HitEvents>("DetectHits")
    .kind(flecs::OnValidate)
    .each([](const Projectile& p, const Position& pos, HitEvents& out) {
        // out.items.push_back({target, p.owner, p.damage});
    });

world.system<HitEvents>("ApplyHits")
    .kind(flecs::PostUpdate)
    .each([](flecs::iter& it, size_t, HitEvents& ev) {
        for (HitEvent& h : ev.items) {
            if (!h.target.is_alive()) continue;
            if (Health* hp = h.target.try_get_mut<Health>()) {
                hp->value -= h.damage;
                if (hp->value <= 0) h.target.stage(it).destruct();
            }
        }
        ev.items.clear();
    });
```

Properties: processing order equals insertion order; nothing structural happens per event; consumers decide the phase; several consumers can read the buffer before the last one clears it. Store targets as world-bound `flecs::entity` or `entity_t`, never as stage handles.

Producers that append to a singleton buffer must be single-threaded systems. For multithreaded producers see [multithreading.md](multithreading.md).

## Custom events

For rare, targeted notifications where the sender should not know the receivers:

```cpp
struct Clicked { int button; };

button.observe<Clicked>([](flecs::entity e, Clicked& c) { /* this button was clicked */ });

button.emit<Clicked>({0});                     // observers run now, synchronously
button.stage(it).enqueue<Clicked>({0});        // inside a system: queued until the merge; payload is copied
```

Query-style observers for a custom event: `world.observer<Position>().event<Explode>().each(...)`, emitted with `world.event<Explode>().id<Position>().entity(e).ctx(Explode{3}).emit()`.

Limits the manual lists: no per-entity queues, no sorting, no peeking, no processing on multiple threads, no bubbling up, no stopping propagation. If the design needs any of those, write a queue.

## Checklist before adding an observer

1. Would a system with a marker term or a buffer do the same job? Prefer it.
2. Is the trigger a real structural or `set` event, not something added only to fire the observer?
3. Does correctness depend on the order of two observers, or of events on different entities? Then it is the wrong tool.
4. Are all writes that should trigger it done with `set`/`assign`/`modified`, never through a raw reference?
5. Is its work cheap enough to run inside a merge on the main thread, possibly thousands of times in one frame?
