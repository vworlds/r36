# Prefabs

A prefab is an entity with the `Prefab` tag that serves as a template. An instance is created with `IsA`. Use prefabs for every kind of entity the game spawns more than once: the design notes say creating entities from prefabs "is also faster, and helps with classifying the different kinds of entities you have".

```cpp
flecs::entity Orc = world.prefab("Orc")
    .set(MaxHealth{80})          // static, Inherit
    .set(Speed{2.5f})            // static, Inherit
    .set(Health{80});            // per-instance, copied

flecs::entity e = world.entity().is_a(Orc).set(Position{10, 0});
```

Prefabs are skipped by ordinary queries. To match them, add `.with(flecs::Prefab)` (only prefabs) or `.query_flags(EcsQueryMatchPrefab)` (prefabs and instances).

## The default is copy

**In Flecs 4, a prefab's components are copied to each instance unless the component is marked `Inherit`.** Older material, and some comments still in the official examples, say components are shared by default. That was Flecs 3.

| `(OnInstantiate, X)` on the component | Instance                                                       | Later change on the prefab        |
| ------------------------------------- | -------------------------------------------------------------- | --------------------------------- |
| `Copy` (default, no trait needed)     | owns its own copy                                              | not seen by existing instances    |
| `Inherit`                             | stores nothing; `get`, `has` and queries resolve to the prefab | seen immediately by all instances |
| `DontInherit`                         | does not get it at all                                         | n/a                               |

```cpp
world.component<MaxHealth>().add(flecs::OnInstantiate, flecs::Inherit);
world.component<SpawnWeight>().add(flecs::OnInstantiate, flecs::DontInherit);
```

Set the policy when registering the component, before prefabs, instances or queries use it.

## Which policy for which component

| Component kind                                                                 | Policy         | Why                                                   |
| ------------------------------------------------------------------------------ | -------------- | ----------------------------------------------------- |
| Per-instance mutable state: position, velocity, health, timers, current target | Copy (default) | plain owned column, fastest to iterate, safe to write |
| Static tuning shared by the kind: max health, speed, damage, ranges, costs     | Inherit        | stored once; edit the prefab to rebalance live        |
| Asset handles: mesh, material, sound set, collision shape                      | Inherit        | the manual's own example of inherited data            |
| Prefab-only metadata: editor info, spawn tables, asset paths                   | DontInherit    | should not reach instances                            |

Do not mark a component `Inherit` when the hot loop that reads it is your bottleneck and the data is tiny. Inherited terms are matched through `IsA` traversal and take a slower per-result path; a copied component is an ordinary column. For most tuning data read alongside per-instance state, the cost is acceptable and the first-party games accept it.

## Rules for inherited components

- **Read them as `const T&`.** A mutable `T&` to an inherited component is a reference to the prefab's own storage. In a test, incrementing it across two instances incremented the prefab's value twice.
- `e.get<T>()` follows `IsA`; `e.get_mut<T>()` and `e.try_get_mut<T>()` do not return inherited components.
- `e.owns<T>()` tells owned from inherited. `e.target_for<T>(flecs::IsA)` returns which prefab supplies it.
- An `OnSet` observer on an inherited component fires once per instance when the prefab's value is set. Setting a value on a prefab with 10 000 instances runs 10 000 observer calls.
- A query term on an inherited component automatically matches through `IsA`. To restrict to owned values: `.term_at(i).self()`.

### Overriding

Adding or setting an inherited component on an instance gives that instance its own copy ("override"). Removing it re-exposes the prefab's value. Each is a table move, so do not flip overrides at runtime.

If every instance of a particular prefab needs its own copy of a component that is otherwise `Inherit`, declare it on the prefab:

```cpp
world.prefab("Boss").is_a(Orc).set_auto_override(MaxHealth{500});   // instances own MaxHealth
```

With the copy default, `auto_override` is only needed for components you marked `Inherit`.

## Initialising per-instance state from static data

A common shape: `MaxHealth` is inherited, `Health` is per instance and should start at max. Options:

- Put both on the prefab with the right values (`Health` is copied). Simplest.
- Initialise in the spawn function: `e.set(Health{e.get<MaxHealth>().value})`.
- Use `With` so the state component is always present when the tuning component is: [../components/design.md](../components/design.md).

## Variants

A prefab can inherit from another prefab. The variant overrides values and adds components or children:

```cpp
flecs::entity Orc     = world.prefab("Orc").set(MaxHealth{80}).set(Speed{2.5f});
flecs::entity OrcBoss = world.prefab("OrcBoss").is_a(Orc).set(MaxHealth{400}).add<Boss>();
```

`inst.has(flecs::IsA, Orc)` is true for an instance of `OrcBoss`, so `.with(flecs::IsA, Orc)` selects the whole family. Several `is_a` on one prefab act as mix-ins (a shared material prefab mixed into several part prefabs).

## Prefab hierarchies

A prefab can have children; each instance gets its own copy of the tree. **Use `flecs::Parent` children for prefab trees.**

```cpp
flecs::entity Turret = world.prefab("Turret").set(Health{100});
flecs::entity Base   = world.prefab(flecs::Parent{Turret}, "Base").set(LocalPos{0, 0});
flecs::entity Head   = world.prefab(flecs::Parent{Turret}, "Head").set(LocalPos{0, 1});
flecs::entity Barrel = world.prefab(flecs::Parent{Head},   "Barrel").set(LocalPos{0.5f, 0});

flecs::entity t = world.entity().is_a(Turret);
```

How the two child storages differ on instantiation:

|                                          | `Parent` prefab children                | `ChildOf` prefab children                      |
| ---------------------------------------- | --------------------------------------- | ---------------------------------------------- |
| New tables per instance                  | none                                    | one set per instance                           |
| Instance child has `(IsA, prefab_child)` | yes                                     | no                                             |
| `Inherit` components on children         | inherited                               | **copied**                                     |
| Instance child names                     | not copied                              | copied                                         |
| Address a part                           | `inst.target(Head)`                     | `inst.lookup("Head")`                          |
| Cost                                     | flattened list appended to known tables | table creation and query matching per instance |

Rules:

- **Never mix the two storages inside one prefab tree.** If any child uses `Parent`, the `ChildOf` children are silently not instantiated.
- **Do not add or remove children of a `Parent`-storage prefab after its first instantiation.** Debug builds abort ("cannot change children of prefab ... after it has been instantiated").
- Give a part its own child entity only when it needs its own identity: its own transform, its own components, separately queried, hidden or destroyed. Otherwise keep the data on the root. Each child is another entity to instantiate, transform and delete.
- Nested prefabs work: a prefab child may itself `is_a` another prefab (`Wheel`), and that prefab's children are instantiated beneath it.

### Slots: getting an instance's part

`SlotOf` was removed in 4.2. With `Parent`-storage prefab children, the prefab child itself is the key:

```cpp
flecs::entity head   = t.target(Head);            // the instance's Head
flecs::entity barrel = head.target(Barrel);       // nested: resolve level by level
```

This is an index lookup, not a stored pair, and works only for direct children stored with `Parent`. It relies on the instance's children staying in the prefab's order: do not delete or reorder the prefab-created children of an instance. Appending extra children afterwards is fine.

If a system needs a part every frame, resolve it once at spawn and store the id in a component on the root (`TurretParts{entity_t head, barrel}`).

## Typed prefabs

A prefab can be bound to a C++ type so code can refer to it without carrying handles:

```cpp
struct Bullet {};
world.prefab<Bullet>().set(Damage{5}).set(Speed{40});
flecs::entity b = world.entity().is_a<Bullet>();
```

Nested types become `ChildOf` children, so typed nesting gives the `ChildOf` prefab behaviour above. Use typed prefabs for flat prefabs and for roots; build part trees with `flecs::Parent`.

## Spawning many

There is no C++ wrapper for bulk creation. The C API works from C++:

```cpp
const ecs_entity_t* ids = ecs_bulk_new_w_id(world, ecs_pair(flecs::IsA, Orc), 1000);
```

The returned array is only valid until the next structural change; copy what you need.

## Changing and deleting prefabs at runtime

- Changing a copied value on a prefab affects only future instances. Changing an inherited value affects all instances at once.
- Adding a component to a prefab after instancing: existing instances see it only if it is `Inherit`.
- Deleting a prefab does **not** delete its instances. They survive, lose the `(IsA, prefab)` pair and lose every inherited component, so queries stop matching them. Delete instances first: `world.delete_with(flecs::IsA, prefab)` removes direct instances (not instances of variants).

## Authoring prefabs as data

Prefabs, variants and scene layout can live in Flecs script files instead of C++, which both first-party games do for all content. See [../architecture/tooling.md](../architecture/tooling.md). Script-defined prefab children use `Parent` storage by default.

## Checklist for a new prefab

1. Every component on it: is it static (register `Inherit`) or per-instance (leave as copy)?
2. Systems that read the static ones take them as `const`.
3. Children use `flecs::Parent`, all of them, and only where a part needs identity.
4. Code reaches parts through `inst.target(Part)`, cached at spawn if used every frame.
5. Variants override values rather than duplicating the prefab.
6. Nothing adds or removes prefab children after the first spawn.
