# Component and relationship traits

A trait is a tag or pair added to the **component entity** (or relationship entity) that changes how Flecs stores or treats it.

```cpp
world.component<T>().add(flecs::Trait);          // on a C++ type
flecs::entity R = world.entity("R").add(flecs::Trait);   // on a runtime relationship
```

Apply traits at registration. Changing them after the component is used or queried aborts.

## Which trait do I want?

| Need                                                                       | Trait                                            |
| -------------------------------------------------------------------------- | ------------------------------------------------ |
| Value shared by all instances of a prefab                                  | `(OnInstantiate, Inherit)`                       |
| Component must not reach prefab instances                                  | `(OnInstantiate, DontInherit)`                   |
| World-global state usable as a plain query term                            | `Singleton`                                      |
| Entity may have only one target for this relationship                      | `Exclusive`                                      |
| Marker or link that would otherwise create a table per value or per target | `DontFragment`                                   |
| One-of-N state that changes often                                          | `DontFragment` + `Exclusive` on the relationship |
| Temporarily switch a component off, keep its value, cheaply                | `CanToggle`                                      |
| Stable address, non-movable type                                           | `Sparse`                                         |
| Adding A must also add B                                                   | `(With, B)` on A                                 |
| Delete owner entities when the target dies                                 | `(OnDeleteTarget, Delete)` on the relationship   |
| Queries should follow the relationship upward                              | `Traversable`                                    |
| `A.add(R, B)` should also give `B` the pair `(R, A)`                       | `Symmetric`                                      |
| `R(A,B)` and `R(B,C)` should make queries see `R(A,C)`                     | `Transitive`                                     |
| Catch misuse of a relationship in debug builds                             | `Relationship`, `Target`, `OneOf`, `Final`       |

## Storage traits

### `DontFragment`

The id is not part of the table type. Adding or removing it never moves the entity and never creates a table. Values live in a per-id sparse set. Implies `Sparse`.

Use it when the alternative would be many small tables:

- a tag or component only a few entities have at a time (`Selected`, `OnFire`, quest flags)
- a relationship with many distinct runtime targets (`Targeting`, `OwnedBy`, `InCell`)
- frequently changing one-of-N state, combined with `Exclusive`

Costs and restrictions (measured in a release build, treat as ratios):

- Iteration is per-entity lookup: about 7-20x slower per entity than table columns. Do not put the main data of a hot loop in it.
- Single operations are not cheaper: add+remove costs about the same as a normal tag; `set` on an existing value is several times slower than on a table component.
- `e.type()` and `e.table()` do not show it. `has`, `get`, `set`, `remove`, wildcard queries, `target()`, `each(R, ...)`, cleanup on target deletion and `OnAdd`/`OnSet`/`OnRemove` observers all work.
- **`Optional` and `Or` query terms on a DontFragment id return wrong results without any error.** In a test, `Position, ?Df` returned only the entities that had `Df`, and `DfA || DfB` returned too few. Treat `optional()` and `or_()` on DontFragment ids as forbidden. `Not` (`without`) works.
- `Monitor` observers do not fire for it.
- The docs list `target_for`, component inheritance and transitivity as unsupported. Do not combine them with DontFragment.
- `(With, X)` on a DontFragment component requires `X` to be DontFragment too.
- If every type in `world.query<Ts...>()` has the compile-time `dont_fragment` trait, Flecs uses a dedicated sparse query that is about 3x faster than the generic path.

### `Sparse`

Values live in a sparse set, but the id **is** still in the table type: adding or removing it still moves the entity. What you get is a stable address and support for non-movable types (applied automatically to those).

Use it for components whose address is handed to other code, or for large values on entities that change archetype often (the value is not copied on each move). Query iteration over a sparse term is roughly 8x slower per entity. In a `run()` callback, access with `it.field_at<T>(index, row)`; `it.field<T>()` asserts. `each()` handles it for you.

### `CanToggle`

```cpp
world.component<Collider>().add(flecs::CanToggle);
e.disable<Collider>();     // queries skip e; value kept; e.has<Collider>() stays true
e.enable<Collider>();
e.enabled<Collider>();
```

Stores an enable bit per entity. The first toggle on an entity adds the bit column to its type (one table move); later toggles are a bit flip, roughly 4x cheaper than add+remove of a tag. Queries on a toggled component pay a small extra cost for every table that has the bit column. Toggling without the trait aborts.

Use it for stun, freeze, cooldown gating, or switching AI or collision off for a while. Note this is per component. `e.disable()` with no type disables the whole entity by adding the `Disabled` tag, which is a table move.

## Prefab traits: `OnInstantiate`

Decides what an instance gets when it is created from a prefab. The default is **Copy**.

| Policy                  | Instance gets                                       | Use for              |
| ----------------------- | --------------------------------------------------- | -------------------- |
| `flecs::Copy` (default) | its own copy                                        | per-instance state   |
| `flecs::Inherit`        | nothing stored; reads resolve to the prefab's value | shared static data   |
| `flecs::DontInherit`    | nothing; not visible on instances                   | prefab-only metadata |

`flecs::Override` no longer exists (renamed `Copy` in 4.2). Full behaviour: [../schema/prefabs.md](../schema/prefabs.md).

## Relationship traits

### `Exclusive`

One target per entity; adding another replaces it. Enforced in all builds. Built in for `ChildOf` and enum relationships. Each change of target is a table move unless the relationship is also `DontFragment`.

### Cleanup: `OnDelete` and `OnDeleteTarget`

What happens to entities that hold a pair when the target is deleted:

```cpp
world.component<OwnedBy>().add(flecs::OnDeleteTarget, flecs::Delete);   // delete owned things with the owner
```

| Policy             | Effect on entities that have `(R, deleted_target)`                       |
| ------------------ | ------------------------------------------------------------------------ |
| `Remove` (default) | the pair is removed; entities survive                                    |
| `Delete`           | the entities are deleted too                                             |
| `Panic`            | abort; use to protect things that must never be deleted while referenced |

`ChildOf` has `(OnDeleteTarget, Delete)` built in, which is why deleting a parent deletes its children. `(OnDelete, X)` is the same choice for when the component or relationship entity itself is deleted. Cleanup order between different entities is not guaranteed; `OnRemove` logic must not depend on it.

This automatic cleanup is the main thing a relationship gives you that an entity handle in a component does not.

### `Traversable`, `Transitive`, `Symmetric`, `Reflexive`

- `Traversable`: queries may walk the relationship with `.up(R)` / `.cascade(R)`, and events propagate along it. Built in for `ChildOf` and `IsA`. Use for your own tree-shaped relationships (`AttachedTo`).
- `Transitive`: queries follow chains (`LocatedIn` room → building → city). It affects queries only; `e.has(R, C)` does not follow the chain.
- `Symmetric`: adding `(R, B)` to `A` also adds `(R, A)` to `B`. For `AlliedWith`, adjacency.
- `Reflexive`: `R(X, X)` is true in queries.

### `With`

`A.add(flecs::With, B)`: adding `A` also adds `B`. On a relationship, `R1.add(flecs::With, R2)` adds `(R2, target)` whenever `(R1, target)` is added. See "Bundles" in [design.md](design.md).

### `PairIsTag`

A pair with this relationship never carries data, even when its target is a component type. Built in for `ChildOf`, `IsA` and enums. Add it to your own tag-like relationships whose targets may be component types.

## Constraint traits (debug-only checks)

`Relationship` (may only be used as the first element of a pair), `Target` (only as the second), `OneOf` (targets must be children of a given entity), `Final` (cannot be inherited from). Violations abort in debug builds and are **not checked in release builds**. They are cheap self-documentation that catches `e.add<Likes>()` when you meant `e.add<Likes>(bob)`. Do not rely on them for runtime validation.

## `OrderedChildren`

Added to a **parent entity**, not a component: `parent.add(flecs::OrderedChildren)`. `parent.children()` then returns children in creation order, and `parent.set_child_order(ids, count)` reorders them. Removing one child becomes O(number of children). Use for UI lists and anything where sibling order is meaningful. It does not affect query order.

## Removed traits

- `Union` is gone. Use `DontFragment` + `Exclusive`.
- `SlotOf` is gone. See slots in [../schema/prefabs.md](../schema/prefabs.md).
