# Relationships (pairs): API and rules

Whether to use a pair at all is decided in [choosing-a-link.md](choosing-a-link.md). This file covers how, once the answer is yes.

## Declaring a relationship

Declare relationships as empty C++ types and register them with traits, like components:

```cpp
struct Team {};          // relationship
struct Red {}; struct Blue {};   // targets known at compile time

world.component<Team>().add(flecs::Exclusive);

struct Targeting {};
world.component<Targeting>()
    .add(flecs::Exclusive)
    .add(flecs::DontFragment);          // many runtime targets: do not create a table per target

struct OwnedBy {};
world.component<OwnedBy>()
    .add(flecs::Exclusive)
    .add(flecs::OnDeleteTarget, flecs::Delete);   // owned things die with the owner
```

For every relationship, decide four things at registration:

1. **One target or many?** One: add `Exclusive`.
2. **How many distinct targets?** Many or runtime-created: add `DontFragment`.
3. **What happens to holders when the target is deleted?** Default removes the pair. `(OnDeleteTarget, Delete)` deletes the holders.
4. **Does it carry data?** See "Pairs with data".

## Using pairs

```cpp
unit.add<Team, Red>();                  // both types
unit.add<Targeting>(enemy);             // type + entity
unit.add(likes, apples);                // two runtime entities

unit.has<Team, Red>();
unit.has<Targeting>(flecs::Wildcard);   // has any target
flecs::entity t = unit.target<Targeting>();     // first target, or 0
unit.remove<Targeting>(flecs::Wildcard);

unit.each<Likes>([](flecs::entity target) { });           // all targets of one relationship
unit.each([](flecs::id id) { if (id.is_pair()) { id.first(); id.second(); } });
```

Querying:

```cpp
// All units of team Red. Table-level match, as fast as a tag.
world.query_builder<Position>().with<Team, Red>().build();

// All units with any team; one result per matching pair, target available.
world.query_builder<Position>().with<Team>(flecs::Wildcard).build()
    .each([](flecs::iter& it, size_t row, Position& p) {
        flecs::entity team = it.pair(1).second();
    });

// "Has at least one", without multiplying results per target.
world.query_builder<Position>().with<Likes>(flecs::Any).build();

// Everything that points at one specific entity, no query object needed.
world.each(world.pair<Targeting>(enemy), [](flecs::entity attacker) { });
```

- `Wildcard` yields one result per matching pair. `Any` yields at most one per entity. Use `Any` unless you need the target.
- `(R, *)` is cheap. `(*, T)` requires scanning each table's type and is not cached; avoid it in hot queries.
- To reuse one query for different targets, use a variable and set it per call. See [../systems/queries.md](../systems/queries.md).

## Pairs with data

A pair can hold a value. Which type supplies the data:

1. If the relationship has `PairIsTag`: no data.
2. If the relationship (first element) is a component type: the pair has that type.
3. Otherwise, if the target (second element) is a component type: the pair has the target's type.

```cpp
struct Stores { int amount; };
depot.set<Stores>(iron, {40});               // (Stores, iron) holds a Stores value
int n = depot.get<Stores>(iron).amount;

struct Begin {}; struct End {};
e.set<Begin, Position>({0, 0});              // Begin is empty, so (Begin, Position) holds a Position
e.set<End, Position>({10, 5});
```

This gives "several instances of one component on an entity", keyed by target: resources per kind, cooldown per ability, reputation per faction. Each distinct key is still a distinct id in the entity's type, so this suits a small fixed key set. For dozens of dynamic keys per entity, a map or array inside one component is simpler and does not fragment.

## Enum relationships

A C++ enum used with `add` is an exclusive relationship whose targets are the enum constants:

```cpp
enum class Stance { Idle, Walking, Running };

e.add(Stance::Walking);                       // (Stance, Walking)
e.add(Stance::Running);                       // replaces Walking
Stance s = e.get_constant<Stance>();
world.system<Position>().with(Stance::Running).each(/* ... */);
world.query_builder().with<Stance>(flecs::Wildcard).build();    // any stance
e.remove<Stance>(flecs::Wildcard);
```

Do not confuse this with `e.set<Stance>(Stance::Idle)`, which stores a plain value. See [../components/api.md](../components/api.md).

## Cleanup when a target is deleted

- Deleting an entity that was never used as a target or as an id costs nothing extra.
- Deleting an entity that is the target of a **fragmenting** pair makes Flecs find every table containing such a pair, move or delete their entities in bulk, and delete those tables. The cost scales with the number of tables and entities that referenced it.
- For a `DontFragment` relationship, cleanup walks the sparse set and touches no tables.

So: short-lived entities must not be targets of fragmenting relationships. A bullet that is the target of `(ThreatenedBy, bullet)` on twenty units creates tables when fired and destroys them on impact.

## Cost summary

| Operation                    | Fragmenting pair               | `DontFragment` pair                    |
| ---------------------------- | ------------------------------ | -------------------------------------- |
| add / remove / change target | table move (~100 ns in a test) | no move (~50-160 ns in a test)         |
| new distinct target          | creates tables                 | creates nothing                        |
| query by exact target        | table-level, fastest           | per-entity                             |
| query `(R, *)`               | table-level                    | per-entity                             |
| `target()`, `has()`          | direct                         | direct                                 |
| delete a target              | bulk table work                | sparse-set walk                        |
| `optional()` / `or_()` on it | fine                           | **silently wrong results: do not use** |

## Rules

- Register relationships with their traits at startup. `Exclusive`, `DontFragment` and cleanup policies cannot be added later.
- A fragmenting relationship's targets should be few and long-lived. If the target is "any unit", it is `DontFragment` or a field.
- Never build pair ids by hand and compare halves with entity ids: the generation bits are stripped inside a pair. Use `id.first()`, `id.second()`, `e.target()`.
- `e.has(R, C)` does not follow `Transitive`; only queries do.
