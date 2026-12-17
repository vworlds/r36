# Mental model: what things cost in Flecs

Read this once. Every design rule in the guide follows from these mechanics.

## Tables

- An entity's **type** is its set of ids: components, tags and pairs. All entities with exactly the same type live in one **table** (archetype). Each component is a contiguous column in that table.
- A **pair** `(Relationship, Target)` is one id. `(ChildOf, a)` and `(ChildOf, b)` are different ids, so they put entities in different tables.
- A query matches **tables**, then walks their columns. Cost per entity is tiny when many entities share few tables, and grows with the number of matched tables. The hierarchy manual says iterating 1 table versus 1000 tables with the same total entities "can be over an order of magnitude" apart.

## What moves an entity (a "structural change")

Adding or removing any fragmenting id moves the entity to another table, copying all of its component values:

- `add`, `remove`, the first `set`/`ensure`/`emplace` of a component
- adding, removing or replacing any pair (`child_of`, `is_a`, changing an `Exclusive` target, changing an enum-relationship value)
- `enable()` / `disable()` of the whole entity (it adds or removes the `Disabled` tag)
- the first `enable<T>()`/`disable<T>()` of a `CanToggle` component on that entity

These do **not** move the entity:

- writing a component it already has (`set`, `assign`, `get_mut`, a `T&` in a system)
- adding or removing a `DontFragment` component or pair
- toggling a `CanToggle` component after the first toggle
- changing the value of a `flecs::Parent` component (reparenting in the non-fragmenting hierarchy; it does move if the depth changes)

Measured in a release build, small components: add+remove of a tag costs about 90 ns, versus 8 ns to `set` an existing component and 0.3 ns per entity to iterate one. Treat these as ratios: a structural change costs roughly 10x a value write and 100x+ an iteration step.

## What creates tables

A new table is created the first time any entity gets a new combination of ids. Table creation is much more expensive than entity creation: the table registers itself for each id and each wildcard form of its pairs, and every cached query must test whether it matches.

The dangerous case is a pair whose **target is an entity created at runtime**: every distinct target is a new id, so a new table per target and per other-component combination.

- 1000 entities each with `(R, unique_target)` created 1001 tables in a test. With `DontFragment` on `R`, the same test created none.
- 100 instances of a prefab with 3 `ChildOf` children created 301 tables. With `flecs::Parent` children, 1.
- Empty tables are not reclaimed automatically. Deleting a pair target deletes its tables immediately, which is also work.

The Flecs docs say storage is "optimized for supporting large amounts (hundreds of thousands) of tables" and immediately add that "fragmentation is a factor to consider". Many tables are survivable. Many tiny tables in the path of a hot query are slow.

## Pointers and handles

- Entity ids are stable handles. Component addresses are not.
- A `T&` or `T*` into a table component is invalidated by a structural change on that entity, by deleting or moving **another** entity in the same table (the last row is swapped in), and by appending entities to the table (the column may reallocate).
- Never hold a component reference across any call that can add, remove, create or delete. Re-`get` it, or hold a `flecs::ref<T>`, or make the component `Sparse` (stable address).
- An entity id is a 32-bit index plus a 16-bit generation. Deleted ids are recycled with a new generation, so a stored handle can be stale: check `is_alive()` before use.

## The four storage choices

| Storage                | How                                | Add/remove               | Query iteration                 | Fragments tables | Stable address |
| ---------------------- | ---------------------------------- | ------------------------ | ------------------------------- | ---------------- | -------------- |
| Table column (default) | nothing                            | table move               | fastest                         | yes              | no             |
| `Sparse`               | trait on component                 | table move               | per-entity lookup, ~8x slower   | yes              | yes            |
| `DontFragment`         | trait on component or relationship | no move                  | per-entity lookup, 7-20x slower | **no**           | yes            |
| `CanToggle` bit        | trait + `enable<T>`/`disable<T>`   | bit flip after first use | small per-table overhead        | once             | n/a            |

`DontFragment` is not faster per operation. Its only benefit is that it creates no tables and causes no table moves. Details and restrictions: [components/traits.md](components/traits.md).

## Deferred changes

While systems run, the world is read-only for structure. Structural changes made through the handles a system is given are queued and applied later at a **merge**. By default there is one merge per frame, at the end. Consequences and the exact rules: [systems/commands-and-staging.md](systems/commands-and-staging.md).

## The four questions

Ask these for every component, tag and relationship before writing it:

1. **How many entities have it?** A handful, or tens of thousands?
2. **How often does it change structurally?** Is it added and removed once in an entity's life, or many times per second?
3. **Who reads it, and together with what?** Which systems iterate it, and which other components do they need in the same loop?
4. **Does anything need to find entities by it?** Must a query select "all entities with this value / pointing at this target", or does only the owner read it?

Question 4 decides between data (a field) and structure (a tag or pair). Questions 1 and 2 decide whether structure is affordable. Question 3 decides how to split components. The worked decision procedure is in [design-process.md](design-process.md).
