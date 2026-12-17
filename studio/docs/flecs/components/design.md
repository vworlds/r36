# Designing components

How to split data into components, what may go inside one, and what must not. API semantics are in [api.md](api.md); storage traits in [traits.md](traits.md).

## Granularity

Default to **small, single-purpose components**. The official design notes say: "If you are choosing between a Transform component or separate Position, Rotation, Scale, Matrix components pick the latter." The reasons given:

- Querying several components adds almost no cost, because system queries are cached.
- A system that needs only `Position` should not pull all of `Transform` through the CPU cache.
- Atomic components rarely need to be re-split later; combined ones do.
- Systems written against atomic components are reusable.

The first-party games follow this strictly. Typical components there hold one to three scalars: `Health{value}`, `Speed{value}`, `Damage{damage, dps}`, `AttackInterval{value}`, `AttackTimer{value}`.

Split two fields into separate components when any of these is true:

- Different systems read them (hot loop reads one, a rare system reads the other).
- One is constant per kind of entity and the other changes per instance (see "Static versus dynamic" below).
- Some entities have one but not the other.
- One changes every frame and the other almost never (it lets change detection and `OnSet` observers stay useful).

Keep fields together when they are always read and written together and never exist alone (`Velocity{x, y}`, `Health{current, max}` is acceptable if `max` is per instance).

Do not split so far that every system needs eight terms to do anything. A system with a long list of optional terms is a sign that either the split is too fine or the system is doing several jobs.

## Static versus dynamic: split them

This is the single most useful structural habit, and both first-party C++ and C games do it.

- **Static tuning data** is identical for every entity of a kind: max health, move speed, damage, attack interval, mesh and material handles, sound sets. Put it in its own components, on the **prefab**, and mark those components `(OnInstantiate, Inherit)` so the value is stored once and shared.
- **Dynamic state** differs per instance: current health, position, velocity, timers, current target. Put it in separate components that each instance owns (the default).

```cpp
struct MaxHealth      { float value; };   // static: lives on the prefab
struct AttackInterval { float value; };   // static
struct Health         { float value; };   // dynamic: per instance
struct AttackTimer    { float value; };   // dynamic

world.component<MaxHealth>().add(flecs::OnInstantiate, flecs::Inherit);
world.component<AttackInterval>().add(flecs::OnInstantiate, flecs::Inherit);
```

Read inherited components as `const T&`. A mutable reference to an inherited component aliases the prefab's storage, so writing through it changes every instance. Details: [../schema/prefabs.md](../schema/prefabs.md).

## Tag, data component, or field?

| The fact is...                                                                | Use                                                                                     |
| ----------------------------------------------------------------------------- | --------------------------------------------------------------------------------------- |
| A value each entity has independently, read by its own systems                | field in a data component                                                               |
| "This entity is an X", stable for the entity's life, and systems select on it | tag (`struct Enemy {};`)                                                                |
| A one-of-N state that systems select on                                       | enum relationship or exclusive pair, see [../schema/patterns.md](../schema/patterns.md) |
| A boolean that flips often, on many entities                                  | field (`bool`), or a `CanToggle` component, not an added/removed tag                    |
| A boolean that is true for few entities and flips rarely                      | tag                                                                                     |
| A link to another entity                                                      | see [../schema/choosing-a-link.md](../schema/choosing-a-link.md)                        |

A tag is structure: adding or removing it is a table move, and each tag doubles the number of possible tables. It pays for itself only when a query uses it to select or exclude entities. A flag that only the owning system inspects belongs in a field.

"Kind" does not always need a tag. In the first-party games, what an entity _is_ is mostly expressed by which data component it has (`Shooter`, `Bomb`, `Zombie`, `Pea`), each carrying that kind's parameters.

## What can be in a component

- Plain data: numbers, small fixed arrays, math types, enums.
- **Entity handles.** Prefer `flecs::entity_t` (8 bytes) or `flecs::entity_view`; a `flecs::entity` works but also stores a world pointer. Flecs does not clean these up when the target dies: check `is_alive()` before use. Storing `flecs::entity_view` makes it a compile error to mutate through the handle without first binding it to a stage.
- **Handles to external resources** as ids or indices: mesh id, physics body id, audio voice id.
- **Containers and non-trivial types.** `std::vector`, `std::string`, `std::unique_ptr`, small maps are all fine; Flecs calls constructors, destructors, copy and move. The design notes call the idea that components must be plain data "a misconception".
- A cached `flecs::query` or `flecs::ref<T>` (commonly inside a singleton).
- A per-frame event buffer (`std::vector<Event>`) inside a **singleton** component.

Requirements Flecs imposes on the type:

| Type property             | Consequence                                                                        |
| ------------------------- | ---------------------------------------------------------------------------------- |
| Not default-constructible | must be created with `emplace<T>(args...)`; `add<T>()` will not compile            |
| Not copyable              | cannot be copied from a prefab to an instance; cannot be an enqueued event payload |
| Not movable               | Flecs registers it as `Sparse` automatically (stable address, slower to query)     |
| Pointer type              | cannot be a component at all (compile error)                                       |
| Empty struct              | it is a tag; `set`/`get` on it assert                                              |

## What must not be in a component

- **Pointers or references to other components' storage** (`Position*`, `Health&`). They dangle after any structural change in that table. Store the entity id and re-fetch, or use `flecs::ref<T>`.
- **Stage handles.** An entity or world handle obtained inside a system or observer is bound to a command queue. Never store it; store the id or convert with `e.id()`.
- **Raw owning pointers** (`new`'d memory with no destructor). The component gets copied, moved and destroyed by Flecs; without RAII this leaks or double-frees. One of the public example games leaks a grid exactly this way. Use `std::unique_ptr`, a container, or an external handle with an `on_remove` hook or `OnRemove` observer.
- **The external system's objects themselves** (a physics body struct, a GPU buffer object, a socket). Keep them in their own system and store a handle. See [../architecture/integration.md](../architecture/integration.md).
- **Self-referential or address-registered data** (an object that hands its own address to another system). Table components are relocated without notice. If unavoidable, mark the component `Sparse`.
- **Hot and cold data together.** A 200-byte component of which the movement loop reads 8 bytes wastes cache. Split it.
- **Data that only one entity ever has** (game clock, input state, config). Make it a singleton.
- **Per-entity copies of constant data.** Put it on the prefab and inherit it.
- **Behaviour.** No virtual methods, no `update()`; logic belongs in systems. Small pure helper methods on the struct are fine.
- **Mutexes and atomics as a way to share a component between threads.** They make the type non-movable (so `Sparse`) and hide a data-flow problem. Fix the system layout instead: [../systems/multithreading.md](../systems/multithreading.md).

## Lists inside components versus one entity per item

A `std::vector<Item>` inside a component is right when the items are **private to the owner**: nothing else queries them, they have no identity of their own, and they live and die with the owner (waypoints of a path, a buff stack read only by the buff system, recipe inputs).

Make each item its own entity when items need independent components, are queried across owners ("all burning items"), are referenced from elsewhere, or move between owners. Then choose how to link them to the owner in [../schema/choosing-a-link.md](../schema/choosing-a-link.md).

## Singletons

Use a singleton for world-global state: game clock, input snapshot, tuning config, event buffers, spatial index, handles to scene roots and frequently used prefabs.

```cpp
struct GameClock { double now; };

world.component<GameClock>().add(flecs::Singleton);   // required for automatic query matching
world.set(GameClock{0});

world.system<Position, const Velocity, const GameClock>("Move")
    .each([](Position& p, const Velocity& v, const GameClock& clock) { /* ... */ });
```

- `world.set<T>()` alone does **not** add the `Singleton` trait. Without the trait, a query term on `T` is an ordinary per-entity term and matches nothing. Add the trait at registration.
- Take the singleton as a system term rather than calling `world.get<T>()` inside the callback: the access is then declared, and `const` documents read-only use.
- Split singletons by concern (`GameClock`, `WaveState`, `CombatIndex`, `PrefabRefs`). One giant context struct with thirty handles becomes a dependency of every system.
- The old `.singleton()` query method and `T($)` syntax no longer exist.

## Bundles: `With`

When component A never makes sense without B, declare it once instead of repeating it at every spawn site:

```cpp
world.component<Velocity>().add(flecs::With, world.component<Position>());
world.component<AttackInterval>().add(flecs::With, world.component<AttackTimer>());
```

Adding `Velocity` now also adds `Position`. Prefabs can then list only the tuning component and get the state component automatically.

## Registration

Register every component explicitly, with all its traits, at startup inside a module, before any entity or query uses it. Traits cannot be changed once a component is in use or has been queried; Flecs aborts with "component is already in use" or "already queried for". See [api.md](api.md) and [../architecture/modules.md](../architecture/modules.md).

## Checklist for a new component

1. Name says what the data **is** (`Health`, `AttackTimer`), not who uses it.
2. Static or dynamic? If static, `Inherit` and put it on prefabs.
3. Which systems read it in the same loop as what? Split if the answer has two disjoint groups.
4. Any field that is a boolean flipped per frame? Keep it a field.
5. Any pointer, reference, or raw owning memory? Replace with id, `ref`, RAII or external handle.
6. Any entity handle? Decide who checks `is_alive()`, or whether it should be a relationship.
7. Does it need reflection (script, editor, save)? Register members: [../architecture/tooling.md](../architecture/tooling.md).
