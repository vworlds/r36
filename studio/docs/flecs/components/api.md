# Component API semantics (C++, Flecs 4.2)

Exact behaviour of the calls that create, read and write components. Several differ from older Flecs versions and from what a reader would guess.

## Registration

```cpp
world.component<Position>();                               // plain
world.component<Mesh>().add(flecs::OnInstantiate, flecs::Inherit);
world.component<Selected>().add(flecs::DontFragment);
```

- Register every component at startup, in a module constructor, with its traits, before creating entities or queries that use it.
- Traits added after the component is in use abort: "cannot change trait ... component is already in use". Traits added after a query on it exists abort: "already queried for (apply traits before creating queries)". `With` is the only exception.
- Implicit registration on first use exists, but it gives you no place to attach traits, and inside a multithreaded system it is a write to a read-only world. The docs recommend it for prototyping only. Defining `FLECS_CPP_NO_AUTO_REGISTRATION` turns any unregistered use into an assert.
- Traits can also be declared on the type, which additionally enables some compile-time fast paths:

```cpp
struct Selected { static constexpr bool dont_fragment = true; };
struct Body     { static constexpr bool sparse = true; BodyId id; };
struct Mesh     { static constexpr auto on_instantiate = flecs::on_instantiate::inherit; MeshId id; };
```

## Read, write, add

| Call                                  | Returns    | Component missing                                        | Fires `OnSet` / `on_set` | Notes                                                             |
| ------------------------------------- | ---------- | -------------------------------------------------------- | ------------------------ | ----------------------------------------------------------------- |
| `e.add<T>()`                          | entity     | adds, default-constructed (or copied from an `IsA` base) | no                       | for tags and pairs mostly                                         |
| `e.set(T{...})`                       | entity     | adds                                                     | **yes**                  | the normal way to give a value                                    |
| `e.assign(T{...})`                    | entity     | **asserts**                                              | **yes**                  | never moves the entity; use when the component must already exist |
| `e.get<T>()`                          | `const T&` | **asserts**                                              | no                       | follows `IsA` (returns inherited values)                          |
| `e.try_get<T>()`                      | `const T*` | `nullptr`                                                | no                       | follows `IsA`                                                     |
| `e.get_mut<T>()`                      | `T&`       | **asserts**                                              | **no**                   | does not return inherited components                              |
| `e.try_get_mut<T>()`                  | `T*`       | `nullptr`                                                | no                       | `nullptr` for an inherited component                              |
| `e.ensure<T>()`                       | `T&`       | adds                                                     | **no**                   | call `e.modified<T>()` yourself if anything listens               |
| `e.emplace<T>(args...)`               | entity     | constructs in place                                      | yes                      | **asserts if already present**                                    |
| `e.modified<T>()`                     |            | asserts                                                  | **yes**                  | also what change detection listens to                             |
| `e.insert([](T& a, U& b){})`          | entity     | adds each                                                | yes                      | set several components in one call                                |
| `e.get([](const T& a, const U& b){})` | `bool`     | returns `false`, lambda not called                       | no                       | safe multi-get                                                    |
| `e.remove<T>()`                       | entity     | no-op                                                    |                          | fires `OnRemove`                                                  |
| `e.has<T>()` / `e.owns<T>()`          | `bool`     |                                                          |                          | `has` follows `IsA`; `owns` does not                              |

Things to remember:

- `get<T>()` returns a **reference** and asserts when the component is missing. Old code that does `const T* p = e.get<T>()` is wrong; use `try_get<T>()` when absence is possible.
- "Asserts" means a debug-build assert. In a release build (`NDEBUG`) the same call dereferences null. Develop against a debug build of Flecs.
- Writing through `get_mut`, `ensure`, or a `T&` in a system does **not** fire `OnSet` and is invisible to change detection. If something depends on being notified, use `set`/`assign` or call `modified<T>()`.
- The world has the same accessors for singletons: `world.set`, `world.get<T>()`, `world.try_get<T>()`, `world.get_mut<T>()`, `world.ensure<T>()`, `world.modified<T>()`. There is no `world.assign`.

Inside systems these calls are queued or not depending on the handle and on whether the component already exists. That table is in [../systems/commands-and-staging.md](../systems/commands-and-staging.md).

## Entity lifecycle and handle checks

```cpp
flecs::entity e = world.entity("Player");     // named; names are unique among siblings
flecs::entity a = world.entity();             // anonymous
e.destruct();                                 // deleting twice is legal
```

| Check                     | id 0                                         | deleted (stale) handle | alive |
| ------------------------- | -------------------------------------------- | ---------------------- | ----- |
| `if (e)` / `e.is_valid()` | false                                        | false                  | true  |
| `e.is_alive()`            | asserts in debug when the handle has a world | false                  | true  |

- Use `is_valid()` (or `if (e)`) when the handle may be zero; `is_alive()` when it is known non-zero.
- Do not use `world.get_alive(id)` as a liveness test. For a stale id that had generation 0 it returns the entity that now occupies that slot.
- Handles stored in components are never cleaned up by Flecs. Either check them every use, or model the link as a relationship so cleanup is automatic: [../schema/choosing-a-link.md](../schema/choosing-a-link.md).
- Named lookups (`world.lookup("A::B")`, `parent.lookup("B")`) are hash lookups, but still do them once at setup and keep the handle. Do not look up by string in per-entity loops.

## `flecs::ref<T>`: repeated access to one entity's component

```cpp
flecs::ref<Stores> depot = depot_entity.get_ref<Stores>();
// later, any number of times:
if (Stores* s = depot.try_get()) { s->amount++; }
```

A ref caches the table and pointer and revalidates with one integer compare. It stays valid across table moves, and `try_get()` returns `nullptr` once the entity is deleted or loses the component. The header documents it as "typically 3-5x faster" than `get`; a test measured about 3x. Use it where one entity repeatedly reads another specific entity's component (a factory reading its input depot, a follower reading its leader). It is not a replacement for iterating with a query.

## Component hooks

Hooks are part of a component's definition: one of each kind per component, set at registration, and cheaper than observers.

```cpp
world.component<BodyHandle>()
    .on_add([](flecs::entity e, BodyHandle& h) { h.id = 0; })
    .on_set([](flecs::entity e, BodyHandle& h) { /* value was assigned */ })
    .on_remove([](flecs::entity e, BodyHandle& h) { physics::destroy(h.id); });
```

- Order: `on_add` hook, `OnAdd` observers, `on_set` hook, `OnSet` observers. On removal: `OnRemove` observers, then `on_remove` hook.
- `on_remove` also runs when the entity is deleted and when the world is destroyed, so it is the right place to release an external resource owned by the component.
- Hooks cannot be changed once the component is in use, and need a component with size (not a tag).
- `on_replace(prev, next)` exists and runs before a new value is written. A component with an `on_replace` hook cannot be used with `ensure`, `get_mut` or `emplace` (debug assert). On the very first `set` of a trivial type, `prev` is uninitialized.
- Hooks versus observers, and when each fits: [../systems/observers-and-events.md](../systems/observers-and-events.md).

## Enums: two different things

```cpp
enum class Stance { Idle, Walking, Running };

e.add(Stance::Walking);        // adds the PAIR (Stance, Stance::Walking): structure, queryable, exclusive
e.set<Stance>(Stance::Idle);   // stores Stance as a plain VALUE in a component column: data
```

- The pair form participates in the entity's type: `world.system<Position>().with(Stance::Running)` selects by state, changing state is a table move, and adding a different constant replaces the previous one.
- The value form is just data: no table move on change, but queries cannot select on it.
- Read the pair form with `e.get_constant<Stance>()` or test with `e.has(Stance::Running)`. `e.has<Stance>()` is true for either form.
- Pick per the four questions in [../mental-model.md](../mental-model.md). State machine patterns: [../schema/patterns.md](../schema/patterns.md).

## Component inheritance

```cpp
struct Unit    { int hp; };
struct Warrior : Unit { int rage; };
world.component<Warrior>().is_a<Unit>();
```

After this, `e.has<Unit>()`, `e.try_get<Unit>()` and `world.query<Unit>()` match entities that only have `Warrior`. The base must be at offset 0 (single, non-virtual inheritance). Register the relationship before creating queries on the base, or mark the base `flecs::Inheritable`. Use it for "is-a-kind-of" tags (`Sword` is an `Item`) and sparingly for data; it is new enough that a flat design is the safer default.
