# Hierarchies: `ChildOf` versus `flecs::Parent`

Flecs 4.2 has two ways to store a parent-child link. They behave almost identically through the API and have opposite cost profiles. Choosing wrong is one of the most expensive schema mistakes.

## The two storages

|                                      | `ChildOf` pair                                                            | `flecs::Parent` component                                                       |
| ------------------------------------ | ------------------------------------------------------------------------- | ------------------------------------------------------------------------------- |
| Create                               | `world.entity("Name").child_of(parent)` or `world.entity(parent, "Name")` | `world.entity(flecs::Parent{parent}, "Name")` or `e.set(flecs::Parent{parent})` |
| Stored as                            | pair `(ChildOf, parent)` in the type                                      | a component value, plus a `(ParentDepth, N)` pair                               |
| Tables                               | one set of tables **per parent**                                          | shared by all parents; split only by depth                                      |
| Children order                       | undefined                                                                 | creation order                                                                  |
| Remove one child                     | O(1)                                                                      | O(number of siblings)                                                           |
| Query `Position, Velocity`           | slower when parents are many (more tables)                                | faster                                                                          |
| Query `(ChildOf, p), Position`       | fastest, table-level                                                      | slower, per-entity check                                                        |
| Query with parent's component (`up`) | fast, cached                                                              | slower, per-entity, not cached                                                  |
| `!(ChildOf, p)` and `                |                                                                           | ` on ChildOf terms                                                              | work | **silently wrong results** |

The choice is per child entity. There is no world setting. `world.scope(...)`, `parent.scope(...)`, `child_of()` and typed nested prefabs always produce `ChildOf` children. Flecs script uses `Parent` for prefab and template children by default.

## Which to use

The hierarchy manual's rule:

- **`ChildOf`** when a parent has many children, or the number and kind of children is not known beforehand. Its example: a scene root with thousands of dynamically created children.
- **`Parent`** when a parent has a small number (dozens) of children, the number and kind is known beforehand, or the hierarchy is deeply nested. Its example: a prefab.

Its three questions before using `ChildOf`: Does the application only access children of a specific parent? Is the number of parents reasonable, "not higher than thousands"? Is the memory overhead acceptable? If any answer is no, use `Parent`.

Applied to games:

| Structure                                                                               | Use                                               |
| --------------------------------------------------------------------------------------- | ------------------------------------------------- |
| Level or scene root holding everything in the level                                     | `ChildOf`                                         |
| Category buckets (`enemies`, `projectiles`, `pickups`) for organisation and bulk delete | `ChildOf`                                         |
| Module and asset namespaces                                                             | `ChildOf` (automatic)                             |
| Parts of a unit: turret head, wheels, weapon mounts, attached effects                   | `Parent`                                          |
| Skeleton or deep transform chain per character                                          | `Parent`                                          |
| UI widget trees with many small containers                                              | `Parent` (ordered children is also what UI wants) |
| Items owned by a unit, when they should die with it                                     | `Parent`                                          |
| Anything instantiated from a prefab, more than a handful of times                       | `Parent`                                          |

Measured: 100 instances of a prefab with 3 children created 301 tables with `ChildOf` children and 1 table with `Parent` children. The manual says switching many small prefab hierarchies to `Parent` "can improve performance and reduce memory footprint by over an order of magnitude".

## What works the same

For both storages: `child.parent()`, `parent.children(fn)`, `child.has(flecs::ChildOf, parent)`, `child.path()`, `world.lookup("A::B::C")`, `parent.lookup("B")`, recursive delete when the parent is deleted, `world.delete_with(flecs::ChildOf, parent)`, `(ChildOf, x)` query terms, `up` and `cascade` traversal, and `OnAdd` observers on `(ChildOf, *)`.

Names are unique per parent. An entity cannot have both a `ChildOf` pair and a `Parent` component; setting one removes the other. A parent may have children of both kinds, **except inside a prefab** (see pitfalls).

```cpp
flecs::entity ship    = world.entity("Ship");
flecs::entity cockpit = world.entity(flecs::Parent{ship}, "Cockpit");
flecs::entity seat    = world.entity(flecs::Parent{cockpit}, "Seat");

seat.parent();                     // cockpit
ship.children([](flecs::entity c) { });
seat.set(flecs::Parent{ship});     // reparent
seat.remove<flecs::Parent>();      // make it a root
ship.destruct();                   // deletes the whole tree
```

`flecs::Parent` is a plain struct with one member, `value` (the parent's id). It has no methods. To read the parent's data: `world.entity(p.value).get<T>()`.

## Scene and bucket pattern (`ChildOf`)

Give each category of runtime entity a named root. It costs one table set per bucket and gives organised tooling views and trivial bulk reset. Both first-party games do this.

```cpp
flecs::entity enemies = world.entity("enemies");
flecs::entity bullets = world.entity("bullets");

world.entity().child_of(enemies).is_a(orc_prefab);

world.delete_with(flecs::ChildOf, enemies);     // wipe the category, keep the bucket
```

A handful of buckets is fine. Do not create a bucket per unit or per player-owned group that changes at runtime; that is the many-parents case.

## Transform propagation

Keep local and world transforms as separate components. Run one system late in the frame (the official modules use `OnValidate`; `PreStore` is the conventional "prepare for rendering" phase).

Simplest correct version, works for both storages and mixed trees:

```cpp
struct LocalPos { float x, y; };
struct WorldPos { float x, y; };

world.system<const LocalPos, const WorldPos*, WorldPos>("PropagateTransforms")
    .kind(flecs::PreStore)
    .term_at(1).parent().cascade()      // the parent's WorldPos, parents before children; optional so roots match
    .each([](const LocalPos& local, const WorldPos* parent, WorldPos& world) {
        world.x = local.x + (parent ? parent->x : 0);
        world.y = local.y + (parent ? parent->y : 0);
    });
```

For `ChildOf` children this is fast and cached. For `Parent` children the `up` part is evaluated per entity and cannot be cached. If `Parent` children dominate and this system shows up in profiles, split it as the manual recommends:

```cpp
// ChildOf-storage entities: classic cascade
auto q_childof = world.query_builder<const LocalPos, const WorldPos, WorldPos>()
    .term_at(1).cascade()
    .without<flecs::Parent>()
    .build();

// Parent-storage entities: no traversal. Read the parent id from the component; group by depth.
auto q_parent = world.query_builder<const LocalPos, WorldPos, const flecs::Parent>()
    .group_by(flecs::ParentDepth)
    .build();

for (int depth = 0; depth < max_depth; depth++) {
    q_childof.set_group(depth).each([](const LocalPos& l, const WorldPos& pw, WorldPos& w) {
        w = {l.x + pw.x, l.y + pw.y};
    });
    q_parent.set_group(depth).each([](flecs::entity e, const LocalPos& l, WorldPos& w, const flecs::Parent& p) {
        const WorldPos& pw = e.world().entity(p.value).get<WorldPos>();
        w = {l.x + pw.x, l.y + pw.y};
    });
}
// Roots (no parent) need their own pass: world = local.
```

Notes:

- `group_by` groups are **not ordered by group id by default**. Iterating all groups in one pass does not give parents-first order. Either loop `set_group(depth)` as above, or add `.query_flags(EcsQueryGroupByOrdered)`. `cascade()` sets ordering for you.
- Change detection (`detect_changes()`, `it.changed()`) works per table. With `Parent` storage, children of many parents share a table, so one moved entity marks them all changed. Recomputing everything is often cheaper than tracking.
- Static geometry does not need per-frame propagation. Tag it and compute once.

## Reading a parent's component

| Need                       | `ChildOf` children                | `Parent` children                                                            |
| -------------------------- | --------------------------------- | ---------------------------------------------------------------------------- |
| In a hot system, per child | `.term_at(i).up()` term           | add `const flecs::Parent&` to the query and `world.entity(p.value).get<T>()` |
| Occasionally               | `e.parent().get<T>()`             | same                                                                         |
| "Does any ancestor have T" | `e.target_for<T>(flecs::ChildOf)` | same                                                                         |

If many children read the same parent value every frame, consider copying that value down once when it changes rather than looking up per child per frame.

## Pitfalls

- **A prefab whose children mix both storages instantiates only the `Parent` children.** The `ChildOf` children are silently dropped. Inside one prefab tree, use one storage.
- `Position, !(ChildOf, root)` returned a `Parent`-storage child of `root` in a test: `Not` and `Or` on `ChildOf` terms ignore `Parent`-storage children without error. `!(ChildOf, *)` did work.
- With `Parent` storage, the instance children of a prefab have **no names**. `inst.lookup("Head")` fails. Use `inst.target(HeadPrefabChild)`: see slots in [prefabs.md](prefabs.md).
- Deleting one child from a `Parent`-storage parent with thousands of siblings is slow. That is the wrong storage for that parent.
- Reparenting a `ChildOf` child is a table move. Reparenting a `Parent` child is a value write, unless its depth changes.
- Each additional nesting level under `Parent` storage is one more table per component set (depth is in the type). Deep is fine; it is far fewer tables than one per parent.
- The official `HierarchiesManual.md` shows `parent.get<Position>()` on a `flecs::Parent` value. That does not compile. See [../reference/doc-errata.md](../reference/doc-errata.md).
