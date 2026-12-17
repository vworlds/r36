# Choosing how to link entities

Every "A is related to B" in a game design must become one of six representations. This file is the decision procedure. Read [../mental-model.md](../mental-model.md) first if terms like "fragmenting" are unfamiliar.

## The six options

| #   | Representation                 | Example                       | Find A's target       | Find all A for a given B                                | Auto-cleanup when B dies   | Tables created                  |
| --- | ------------------------------ | ----------------------------- | --------------------- | ------------------------------------------------------- | -------------------------- | ------------------------------- |
| 1   | Entity id in a component field | `Target{flecs::entity_t e}`   | field read            | not possible without a scan                             | **no**, check `is_alive()` | none                            |
| 2   | Fragmenting pair               | `(Team, Red)`                 | `a.target<Team>()`    | fast table-level query                                  | yes                        | one per target and archetype    |
| 3   | `DontFragment` pair            | `(Targeting, enemy)`          | `a.target(Targeting)` | per-entity query, works                                 | yes                        | **none**                        |
| 4   | `ChildOf` hierarchy            | `(ChildOf, scene)`            | `a.parent()`          | fast table-level query, `children()`                    | yes, children deleted      | one per parent and archetype    |
| 5   | `flecs::Parent` hierarchy      | `Parent{turret}`              | `a.parent()`          | `children()` is direct; filtered queries are per-entity | yes, children deleted      | none per parent (one per depth) |
| 6   | External index in a singleton  | grid, octree, `unordered_map` | your code             | your code                                               | you maintain it (observer) | none                            |

## Decision procedure

Answer in order. Stop at the first match.

1. **Does anything need to find "all A linked to this B", or need the link removed automatically when B dies?**
   No to both: use **option 1**, an entity id in a component. This is the most common answer, and it is what the first-party games use for "current target", "owner", "attached part" and "source of this request". They guard every use with an alive check.

2. **Is it ownership with lifetime, where A should be deleted with B and may need B's transform or name scope?**
   It is a hierarchy. Go to [hierarchies.md](hierarchies.md) to pick `ChildOf` (few parents with many children) or `Parent` (many parents with few children).

3. **Is it a spatial or proximity question ("what is near", "what is in this cell")?**
   Use **option 6**. Flecs has no spatial index. Build a grid or tree in a singleton, rebuilt each frame from a cached query or maintained by observers. Coarse streaming cells with few distinct values can be a pair plus `group_by`: see "World cells" in [patterns.md](patterns.md).

4. **How many distinct targets B will exist at once, and are they created at runtime?**
   - A small, fixed set known at startup (teams, factions, damage types, equipment slots, states, layers, up to a few dozens): **option 2**, a fragmenting pair. This is where relationships shine: queries select by target at table level for free.
   - Many, or created and destroyed during play (every unit, every item, every bullet): **option 3**, a `DontFragment` pair, usually with `Exclusive`. Or reconsider option 1 plus a reverse index if the reverse lookup is rare.

5. **Does the link change often (per second or faster, on many entities)?**
   Every change of a fragmenting pair is a table move. Prefer option 1 or option 3.

## Why not always use pairs?

Because a pair is structure, not data. With a fragmenting relationship, each distinct target is a distinct id, so entities pointing at different targets live in different tables. With a thousand distinct targets you get a thousand tables of a few entities each, and every query over those entities slows down by the table count, not the entity count. A test with 1000 entities each holding `(R, unique_target)` produced 1001 tables.

Symptoms that a fragmenting pair was the wrong choice:

- its targets are gameplay entities that spawn and die (units, projectiles, pickups)
- queries that never mention the relationship got slower after it was added
- the table count grows with playtime

## Why not always use an id in a component?

Because Flecs then knows nothing about the link:

- No reverse lookup. "Who targets me?" becomes a scan of every `Target` component.
- No cleanup. When the target dies the id dangles until someone checks.
- No query selection. "All units of team Red" cannot be answered at table level.

The official design notes list the signs that a field should become a relationship: you need to find all entities that point at a specific entity; you need several instances of the same component on one entity; you are building a container such as an inventory; you want to group entities by cell or layer and look up a group; you have an enum and want to query for one of its constants.

## Worked examples

| Game concept                                       | Answers                                                           | Choice                                                                                       |
| -------------------------------------------------- | ----------------------------------------------------------------- | -------------------------------------------------------------------------------------------- |
| Unit's current attack target                       | only the unit reads it; changes often; target is a runtime entity | 1: `Target{entity_t}` + `is_alive()`                                                         |
| Unit's team, 4 teams                               | queries select by team; fixed small set; rarely changes           | 2: `(Team, Red)`, `Exclusive`                                                                |
| Which player owns this building, 8 players         | select by owner for UI and income; small set                      | 2: `(OwnedBy, player)`, `Exclusive`                                                          |
| Which unit carries this item, thousands of units   | need "items of unit X"; targets are runtime entities; many        | 3: `(CarriedBy, unit)`, `DontFragment` + `Exclusive`; or 5 if items should die with the unit |
| Turret barrel attached to turret base              | lifetime and transform follow the base; many turrets              | 5: `flecs::Parent` child, from a prefab                                                      |
| All entities of the current level                  | bulk delete on unload; one parent, thousands of children          | 4: `(ChildOf, level_root)`                                                                   |
| Projectile's shooter, for kill credit              | only read on hit; shooter may be dead                             | 1: `Shooter{entity_t}` + `is_alive()`                                                        |
| Enemies within 10 m                                | spatial                                                           | 6: grid or tree in a singleton                                                               |
| Unit AI state, 6 states, changes every few seconds | systems select by state                                           | 2: enum pair; see state machines in [patterns.md](patterns.md)                               |
| Status effects, changing several times a second    | selected by a few systems; few entities have each                 | 3: `DontFragment` tags or pairs, or a timer component                                        |
| Squad membership, hundreds of squads               | "members of squad X" needed; squads are runtime entities          | 3: `(MemberOf, squad)`, `DontFragment` + `Exclusive`                                         |
| Allied factions                                    | symmetric, small fixed set                                        | 2: `(AlliedWith, faction)` with `Symmetric`                                                  |
| Room inside building inside city                   | containment chain, queries want "everything in city"              | 2 with `Transitive`, targets are few static places                                           |

## Making the choice reversible

Wrap link access in two small functions (`set_owner(e, owner)`, `owner_of(e)`) and one query-building helper. Changing representation later then touches three places. Decide by measurement when unsure: build a representative world and compare table count, matched tables of the hot queries, and frame time ([../architecture/tooling.md](../architecture/tooling.md)).
