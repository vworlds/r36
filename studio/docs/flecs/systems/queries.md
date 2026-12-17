# Queries

Systems are queries with scheduling. This file covers standalone queries and the query features that matter for game code.

## Cached or uncached

|                                | Uncached                              | Cached                                                                                                                            |
| ------------------------------ | ------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------- |
| Create                         | cheap (under a microsecond in a test) | expensive: matches all existing tables, registers for table events (about 20x more in a small test world; grows with table count) |
| Iterate                        | finds matching tables each time       | walks a prematched list; fastest                                                                                                  |
| Cost when a new table appears  | none                                  | every cached query tests it                                                                                                       |
| Can be created inside a system | yes                                   | **no, aborts**                                                                                                                    |

What you get by default:

| API                                                                                                              | Result                                              |
| ---------------------------------------------------------------------------------------------------------------- | --------------------------------------------------- |
| `world.system<...>()`                                                                                            | cached                                              |
| `world.observer<...>()`                                                                                          | uncached, always                                    |
| `world.query<T...>()`, `world.query_builder<T...>().build()`                                                     | **uncached**                                        |
| `...query_builder<T...>("Name")`, `.cached()`, or any use of `order_by`, `group_by`, `cascade`, `detect_changes` | cached                                              |
| `world.each([](T&...) {})`                                                                                       | builds and discards an uncached query on every call |
| `world.each<T>(fn)`, `world.each(pair, fn)`, `world.count<T>()`                                                  | no query; walks the component index                 |

Rules:

- A query run every frame: create it once at startup with `.cached()`, store it (module struct, singleton, lambda capture), reuse it.
- A one-off lookup with runtime-only parameters: an uncached query is correct.
- **Never create a cached query per frame or per call.** Besides the cost, an anonymous cached query is not freed when its C++ handle goes out of scope (it owns an entity). Call `q.destruct()` if a cached query must be temporary. A test creating 1000 scoped cached queries left 1000 entities behind.
- Use `.cached()`, not `.cache_kind(flecs::QueryCacheAll)`. `QueryCacheAll` fails to build for many ordinary queries (anything with a `ChildOf` term or traversal, `order_by`, a singleton or fixed-source term, a `CanToggle` component). A failed build logs an error and returns an invalid query (`if (!q)`).
- `.cached()` caches what it can and evaluates the rest per iteration. If nothing is cacheable (for example a query with only a `(ChildOf, x)` term, or only `Sparse` terms) you silently get an uncached query. Check with `q.plan()` when it matters.

For plain component queries over few tables, a stored uncached query is not much slower than a cached one. The cached advantage grows with table count and with traversal, wildcard and `without` terms.

```cpp
struct Queries {                                    // stored once
    flecs::query<const Position, const Health> targets;
};
world.set(Queries{ world.query_builder<const Position, const Health>().cached().build() });
```

## Terms

```cpp
world.query_builder<Position, const Velocity>()     // fields 0 and 1, passed to each()
    .with<Enemy>()                                  // must have; field 2, no data
    .without<Dead>()                                // must not have
    .with<Shield>().optional()                      // may have; check it.is_set(i)
    .with<Player>().or_().with<Npc>()               // either; an or-chain is ONE field
    .with<Team>(Red)                                // pair
    .with<Likes>(flecs::Wildcard)                   // any target, one result per pair
    .with<Likes>(flecs::Any)                        // any target, at most one result
    .build();

world.query<Position, const Armor*>();              // pointer type = optional; nullptr when absent
```

- Field indices are zero-based and count an or-chain once.
- Queries made only of `without` / `optional` terms match almost everything and are expensive; always include a positive term.
- Tags in the template list must be taken by value in `each`; simpler to add them with `.with<Tag>()`.
- Prefabs and disabled entities are skipped unless asked for.

### Access

`const T` (or `.in()`) marks a term read-only. Mark every term the code does not write. It keeps change detection accurate and is required for terms sourced from other entities (inherited, parent, singleton), which default to read-only. `.inout_none()` means "match only, never touch the data".

### Data from elsewhere

```cpp
.term_at(1).up()                    // from the parent chain (ChildOf)
.term_at(1).up(flecs::IsA)          // from the prefab chain; the component must be Inherit
.term_at(1).self().up()             // own value if present, else an ancestor's
.term_at(1).cascade()               // like up(), and results ordered parents-first
.term_at(1).src(some_entity)        // from one fixed entity
```

- With no traversal specified, a term matches the entity itself; components marked `Inherit` additionally match through `IsA` automatically.
- `up()` without an argument follows `ChildOf` (it followed `IsA` in Flecs 3).
- In `each`, shared values just arrive as the argument. In `run`, a shared field has one element: check `it.is_self(i)` and index `[0]` when it is not self.
- Singletons: give the component the `Singleton` trait and list it as a normal term. `.singleton()` no longer exists.
- Traversal over `flecs::Parent`-storage hierarchies is evaluated per entity and is slower: [../schema/hierarchies.md](../schema/hierarchies.md).

## One query, many targets: variables

Instead of building a query per target at runtime, parameterise one:

```cpp
auto q = world.query_builder<const Item>("ItemsIn")      // named, therefore cached
    .with<ContainedBy>("$container")
    .build();
int var = q.find_var("container");                       // resolve once

q.set_var(var, chest).each([](flecs::entity item, const Item&) { /* items in chest */ });
q.set_var(var, backpack).each(/* ... */);
```

For the simplest case, "all entities that have pair `(R, x)`", no query is needed: `world.each(world.pair<ContainedBy>(chest), fn)`.

## Grouping

`group_by` partitions the matched tables by a key so one group can be iterated directly:

```cpp
auto q = world.query_builder<Npc, Position>().group_by<WorldCell>().build();
q.set_group(cell).each([](Npc&, Position&) { /* only this cell */ });
```

- The key is computed per table: it must be a pair target or a tag, not a component value.
- `set_group` is a hash lookup. This is the documented mechanism for world cells and layers.
- Groups are **not ordered by id** unless `.query_flags(EcsQueryGroupByOrdered)` is set. The query manual still says they are sorted.
- Do not combine `group_by` + `order_by` + `set_group`.

## Sorting

```cpp
auto q = world.query_builder<const Depth, const Sprite>()
    .order_by<Depth>([](flecs::entity_t, const Depth* a, flecs::entity_t, const Depth* b) {
        return (a->value > b->value) - (a->value < b->value);
    })
    .build();
```

Sorting physically reorders the rows of matched tables and rebuilds an ordered view whenever the sort component or the entity set changed. The source comment: "Resorting is a very expensive operation ... should only be used for data that doesn't change often." Two queries sorting the same tables differently re-sort each other on every iteration.

Use it for things like UI lists or draw order that changes rarely. For per-frame depth sorting of many moving sprites, extract to an array and sort that.

## Change detection

```cpp
auto q = world.query_builder<const Position, Bounds>().detect_changes().build();   // flag is required

q.run([](flecs::iter& it) {
    while (it.next()) {
        if (!it.changed()) { it.skip(); continue; }       // skip(): do not mark Bounds as changed
        auto p = it.field<const Position>(0);
        auto b = it.field<Bounds>(1);
        for (auto i : it) { /* recompute b[i] from p[i] */ }
    }
});
```

- Granularity is per table and per component, not per entity.
- Detected: `set`, `assign`, `modified<T>()`, add/remove, and **any iteration by a query or system that has the component as a non-const term**, unless it called `it.skip()`.
- Not detected: writes through `get_mut`, `ensure` or a `flecs::ref` without a following `modified<T>()`.
- Therefore change detection only works in a codebase where read-only terms are consistently `const`.
- `q.changed()` asserts unless the query was built with `.detect_changes()`.

## Iterating

```cpp
q.each([](Position& p, const Velocity& v) { });
q.each([](flecs::entity e, Position& p) { });
q.run([](flecs::iter& it) { while (it.next()) { auto p = it.field<Position>(0); for (auto i : it) { } } });

q.count();   q.is_true();   q.first();
flecs::entity e = q.find([](const Position& p) { return p.x > 10; });
```

- Breaking out of a `run` loop early requires `it.fini()`. `first`, `find` and `is_true` handle that.
- Adding, removing or deleting through a world-bound handle while iterating aborts with `LOCKED_STORAGE`. Iterate with a stage: `q.iter(stage).each(...)` then `stage.merge()` ([commands-and-staging.md](commands-and-staging.md)).
- Inside a system, iterate a captured query with the system's context: `q.iter(it).each(...)`.
- `Sparse` and `DontFragment` fields in `run` must be read with `it.field_at<T>(index, row)`.

## What is slow

| Query shape                                   | Why                                                       | Alternative                                                                        |
| --------------------------------------------- | --------------------------------------------------------- | ---------------------------------------------------------------------------------- |
| Hot query matching hundreds of small tables   | per-table overhead dominates                              | reduce fragmentation: [../schema/choosing-a-link.md](../schema/choosing-a-link.md) |
| `(*, Target)` wildcard in first position      | scans each table's type; not cached                       | query by relationship, or `world.each(pair, fn)`                                   |
| Terms on `DontFragment` / `Sparse` components | per-entity lookup, never cached                           | keep hot data in table components                                                  |
| `optional()` / `or_()` on `DontFragment` ids  | **wrong results**                                         | restructure                                                                        |
| `up()` over `Parent`-storage children         | per-entity, uncached                                      | read `flecs::Parent` and fetch manually                                            |
| `order_by` on frequently changing data        | re-sorts tables                                           | sort an extracted array                                                            |
| Member-value queries (`"Comp.member"`)        | scans every instance; also needs a non-default build flag | a pair or tag                                                                      |
| Query created per call                        | creation cost, possible leak                              | create once                                                                        |
| Nested query per outer entity                 | O(N×M)                                                    | spatial index, grouping, variables                                                 |

## Inspecting

- `q.str()`: the query as text. `q.plan()`: how it will be evaluated.
- `ecs_query_count(q)`: `results`, `entities`, `tables`. Entities divided by tables is the average table fill of that query; the best single fragmentation number for a hot system.
- The explorer lists named queries and systems with timing and matched table counts: [../architecture/tooling.md](../architecture/tooling.md).
