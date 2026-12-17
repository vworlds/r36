# Schema patterns: good and bad

Concrete entity/relationship layouts for common game concepts. Each entry gives the recommended shape, when to switch to an alternative, and the shape to avoid. The reasoning behind all of them is in [choosing-a-link.md](choosing-a-link.md) and [../mental-model.md](../mental-model.md).

Contents: [Kinds of entity](#kinds-of-entity) · [Per-entity state machine](#per-entity-state-machine) · [Game-wide state](#game-wide-state) · [Teams and factions](#teams-and-factions) · [Targeting](#targeting) · [Inventory](#inventory) · [Equipment](#equipment) · [Parts and attachments](#parts-and-attachments) · [Levels and scenes](#levels-and-scenes) · [Spatial lookups](#spatial-lookups) · [World cells](#world-cells) · [Events and damage](#events-and-damage) · [Timers and cooldowns](#timers-and-cooldowns) · [Status effects](#status-effects) · [Selection and other sparse markers](#selection-and-other-sparse-markers) · [Death and despawn](#death-and-despawn) · [Projectiles and particles](#projectiles-and-particles) · [Definitions as entities](#definitions-as-entities) · [Graphs](#graphs) · [Bad schemas at a glance](#bad-schemas-at-a-glance)

## Kinds of entity

**Good.** A kind is a prefab. What an entity can do is the set of components it has. Families are prefab variants.

```cpp
flecs::entity Unit   = world.prefab("Unit").set(MaxHealth{50}).set(Health{50});
flecs::entity Archer = world.prefab("Archer").is_a(Unit).set(Range{12}).set(AttackInterval{1.2f});

world.query_builder<Position>().with(flecs::IsA, Archer).build();   // all archers, including variants of Archer
```

**Bad.** A C++ class hierarchy (`Archer : Unit : GameObject`) mirrored next to the ECS. A `UnitType` enum field with a `switch` in every system. One tag per kind when the kind already has a distinguishing data component.

## Per-entity state machine

Three valid shapes. Choose by how often the state changes and whether systems select on it.

| Shape                                     | Change cost | Systems can select by state | Use when                                                                                   |
| ----------------------------------------- | ----------- | --------------------------- | ------------------------------------------------------------------------------------------ |
| Enum pair: `e.add(AiState::Chase)`        | table move  | yes, table-level            | few states, changes at most a few times per second per entity, different systems per state |
| `DontFragment` + `Exclusive` relationship | no move     | yes, per-entity             | changes often, or many state machines per entity                                           |
| Enum value in a component field           | value write | no                          | only one system reads it and branches                                                      |

```cpp
enum class AiState { Idle, Patrol, Chase, Attack, Flee };

// One system per state; each matches only entities in that state.
world.system<Position, const Target>("ChaseSystem")
    .with(AiState::Chase)
    .each([](flecs::entity e, Position& p, const Target& t) {
        // ...
        e.add(AiState::Attack);      // transition: replaces Chase, applied at the next merge
    });
```

Keep state identity separate from state data. `AiState::Attack` says which mode; `AttackTimer`, `Target`, `Path` hold the data and stay on the entity across states. Do not add and remove a data component per state transition unless other systems need to select on its presence.

Frequent-change variant:

```cpp
struct Movement {};  struct Walking {};  struct Running {};
world.component<Movement>().add(flecs::Exclusive).add(flecs::DontFragment);
e.add<Movement, Running>();            // replaces the previous target, no table move
world.query_builder<Position>().with<Movement, Running>().build();
```

**Bad.** Mutually exclusive tags (`Idle`, `Chasing`, `Attacking`) maintained by hand: nothing enforces exclusivity and each transition is two structural changes. A state pair on thousands of entities that flips every frame.

## Game-wide state

**Good.** One exclusive state on a singleton, used as a term in the systems that should only run in that state. Pausing becomes "those systems stop matching". All five first-party games do this.

```cpp
enum class GameState { Title, Playing, Paused, GameOver };

world.component<GameState>().add(flecs::Singleton);
world.add(GameState::Title);                        // set / change state

world.system<Position, const Velocity>("Move")
    .with(GameState::Playing)                       // only runs while playing
    .each([](Position& p, const Velocity& v) { /* ... */ });
```

For larger mode switches (menu versus game with disjoint system sets) a pipeline per scene also works; see the official `scene_management` example. Disabling a module entity (`world.entity<my_module>().disable()`) switches off all its systems at once.

**Bad.** A global `bool paused` checked at the top of every system.

## Teams and factions

**Good.** A fragmenting exclusive pair with a small fixed target set.

```cpp
struct Team {};
world.component<Team>().add(flecs::Exclusive);
flecs::entity Red = world.entity("Red"), Blue = world.entity("Blue");

unit.add<Team>(Red);
world.query_builder<const Position>().with<Team>(Red).build();    // table-level selection
```

Team data (colour, resources, score) goes in components on the team entity. Alliances between teams: `(AlliedWith, team)` with `Symmetric`.

**Switch** to a `TeamId{uint8_t}` field if nothing ever selects by team in a query. **Switch** to `DontFragment` if "teams" are really hundreds of runtime groups (squads, guilds).

## Targeting

**Good.** An entity id in a component, checked for liveness. This is what every first-party example does.

```cpp
struct Target { flecs::entity_t value; };

world.system<const Position, Target>("Aim").each([](flecs::iter& it, size_t, const Position& p, Target& t) {
    flecs::entity target = it.world().entity(t.value);
    if (!t.value || !target.is_alive()) { t.value = 0; return; }
    const Position& tp = target.get<Position>();
    // ...
});
```

**Switch** to `(Targeting, enemy)` with `DontFragment` + `Exclusive` when the game needs "who is targeting me" (threat lists, aggro UI, break-target-on-stealth). The pair is then removed automatically when the target dies.

**Bad.** A fragmenting `(Targeting, enemy)` pair: one table per targeted enemy, a table move on every retarget, and table deletion every time an enemy dies.

## Inventory

Pick by scale and by what queries need.

| Situation                                                                 | Shape                                                                                                                                       |
| ------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------- |
| Items are just counts of a kind (resources, ammo, currency)               | pair with data keyed by item kind: `(Stores, Iron) = {40}`. No item entities.                                                               |
| Items are entities; few containers in the world (one player, some chests) | `(ContainedBy, container)`, `Exclusive`, fragmenting. Simple, table-level "items in X". This is the official `inventory_system` example.    |
| Items are entities; many containers (every NPC has one)                   | `(ContainedBy, container)` with `DontFragment` + `Exclusive`; or `flecs::Parent{container}` when items should be deleted with the container |
| Items never need their own components or identity                         | `std::vector<ItemStack>` in an `Inventory` component                                                                                        |

```cpp
struct ContainedBy {};
world.component<ContainedBy>().add(flecs::Exclusive).add(flecs::DontFragment)
     .add(flecs::OnDeleteTarget, flecs::Delete);       // items die with their container

item.add<ContainedBy>(chest);                           // moving an item = replacing the target
world.each(world.pair<ContainedBy>(chest), [](flecs::entity item) { /* list contents */ });
```

Item definitions (name, icon, base stats) are prefabs; item instances `is_a` them and add per-instance state (`Durability`, `Amount`). Stackable items are one entity with an `Amount`.

**Bad.** Fragmenting `ContainedBy` with a container per NPC in a world of thousands of NPCs. An inventory entity per unit as a `ChildOf` parent of the items (many small parents). Storing `Item*` pointers.

## Equipment

**Good.** Slots are a small fixed set, so the slot is a good pair target; the item is the data.

```cpp
struct Equipped { flecs::entity_t item; };     // relationship with data
struct MainHand {}; struct OffHand {}; struct Head {};

unit.set<Equipped, MainHand>({sword.id()});     // (Equipped, MainHand) = {sword}
flecs::entity_t weapon = unit.get<Equipped, MainHand>().item;

world.query_builder<const Position>().with<Equipped, MainHand>().build();   // everyone with something in main hand
```

Slot count is small and fixed, so this fragments by "which slots are filled", which is bounded. If an equipped item also has a visual part, that part is a `Parent` child of the unit.

**Bad.** `(EquippedBy, unit)` fragmenting pair on the item, with one target per unit.

## Parts and attachments

**Good.** Parts are `flecs::Parent` children defined on the prefab; code reaches them with `inst.target(PartPrefab)`. See [prefabs.md](prefabs.md) and [hierarchies.md](hierarchies.md).

To switch a part on and off (a laser beam, a muzzle flash), enable and disable the part entity or toggle a `CanToggle` component, rather than creating and deleting it.

**Bad.** `ChildOf` parts on a prefab instantiated hundreds of times. Looking parts up by name every frame.

## Levels and scenes

**Good.** One root per level and per category, `ChildOf` children, bulk delete on unload.

```cpp
flecs::entity level = world.entity("level");
world.entity().child_of(level).is_a(Tree).set(Position{4, 9});
world.delete_with(flecs::ChildOf, level);       // unload
```

Restart is "delete the children of the buckets, then re-run the scene setup". Things that survive level changes (player profile, settings) simply live outside the level root.

## Spatial lookups

**Good.** A spatial structure owned by a singleton, outside the ECS storage. Two variants seen in practice:

- **Fixed tile grid** (tile games): `std::vector<flecs::entity_t> cells` in a singleton, kept in sync by observers on the component that places an entity (`OnSet` registers, `OnRemove` clears).
- **Moving entities**: a uniform grid or tree rebuilt every frame from a cached query by one system early in the frame, then read by later systems.

```cpp
struct SpatialGrid { /* cell -> small list of entity ids + positions */ };
world.component<SpatialGrid>().add(flecs::Singleton);

world.system<SpatialGrid>("BuildGrid").kind(flecs::PreUpdate) /* clear, then fill from a stored query */;
world.system<const Position, Target, const SpatialGrid>("FindTarget") /* reads the grid */;
```

**Bad.** A nested query over all candidates inside a per-entity loop (O(N×M)); acceptable only for small counts. A `(InCell, cell)` pair updated every time an entity crosses a fine-grained cell boundary.

## World cells

For coarse partitioning where entities rarely change cell (streaming regions, rooms, floors) and systems process one cell at a time, a pair plus `group_by` is the documented pattern:

```cpp
struct WorldCell {};
auto q = world.query_builder<Npc, Position>().group_by<WorldCell>().build();
q.set_group(cell_entity).each([](Npc&, Position&) { /* only this cell */ });
```

The query manual calls grouped iteration "one of the fastest available mechanisms for finding entities". The group key must be a pair target or tag (it is computed per table), and every cell multiplies the tables of the entities in it. Keep cells coarse and few.

## Events and damage

**Good.** A per-frame buffer in a singleton. Producers append; one system consumes and clears.

```cpp
struct DamageEvent  { flecs::entity target; float amount; flecs::entity_t source; };
struct DamageEvents { std::vector<DamageEvent> items; };
world.component<DamageEvents>().add(flecs::Singleton);
world.set(DamageEvents{});

// producer:  events.items.push_back({target, 10, attacker});
// consumer, in a later phase: apply to Health, then events.items.clear();
```

Order of processing is the order of insertion; nothing is hidden; it costs a `push_back`. The observer manual itself says "a basic event queue is always going to outperform observers".

**Bad.**

- An entity per event (`world.entity().set(DamageEvent{...})`): creation, table move, and deletion per hit.
- Adding a tag or component just to make an observer fire. The observer manual calls this out as an expensive and unreliable use, because command batching changes when and whether events are emitted.
- A chain of observers (hit → damage → death → loot → score). Observer order is undefined and control flow becomes invisible.

Observers remain right for sparse lifecycle reactions: [../systems/observers-and-events.md](../systems/observers-and-events.md).

## Timers and cooldowns

**Good.** A float in a component, counted down by a system. Static interval on the prefab, running timer per instance.

```cpp
struct AttackInterval { float value; };   // Inherit
struct AttackTimer    { float value; };   // per instance

world.system<AttackTimer, const AttackInterval>("Attack")
    .each([](flecs::iter& it, size_t, AttackTimer& t, const AttackInterval& iv) {
        t.value -= it.delta_time();
        if (t.value > 0) return;
        t.value += iv.value;
        // fire
    });
```

Per-ability cooldowns on one unit: a small fixed array in one component, or pairs with data keyed by ability (`(Cooldown, Fireball) = {1.5}`) when the ability set is small and systems select on "has cooldown for X".

Flecs timers (`.interval()`, `.rate()`) schedule **systems**, not per-entity timers. Use them for "run this system once a second".

## Status effects

| Situation                                                                 | Shape                                                                                                 |
| ------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------- |
| Few effect kinds, each processed by its own system, lasting seconds       | a data component per effect with remaining time (`Burning{left, dps}`); the system removes it at zero |
| Many effect kinds, sparse, changing often                                 | the same components marked `DontFragment`                                                             |
| Effect temporarily suppresses a capability (stun disables AI)             | `CanToggle` on the capability component; `e.disable<Ai>()`                                            |
| Stacks of arbitrary effects on one entity, read only by the effect system | `std::vector<Effect>` in one component                                                                |

**Bad.** Ordinary add/remove tags for effects that are applied and expire many times a second across many entities.

## Selection and other sparse markers

A marker that only a few entities have at a time, toggled by input: `DontFragment` tag. It never moves the entity or creates a table. Query it with a plain `with<Selected>()` term; do not use it as `optional()` or in `or_()`.

## Death and despawn

**Good.** Delete from the system that decides it; the delete is queued and applied at the merge. Until then the entity still exists, so later systems in the same frame must tolerate it (skip when `health <= 0`).

When several systems need a "dying" phase (death animation, loot, score), make it a state: replace the `Alive`-side component or state pair with a `Corpse{timer}` component, let systems process corpses, and delete when the timer ends.

Release external resources in an `on_remove` hook or `OnRemove` observer, which also runs at world teardown. There is no "entity deleted" event; observe removal of a component instead.

## Projectiles and particles

Gameplay projectiles (they hit things, carry damage and an owner) are entities from a prefab, in a `ChildOf` bucket.

Purely visual particles are **not** entities at scale. Keep them in a pooled array inside a component or in the renderer, driven by emitter entities. The older public tower-defence demo spawns dozens of entities per explosion; the newer first-party games moved particles into pooled component storage.

## Definitions as entities

Static game data (item definitions, abilities, recipes, tech nodes, enemy types) works well as named prefab or plain entities with components. Other data refers to them by entity id, and they are editable in the explorer and authorable in script.

```cpp
struct Recipe { flecs::entity_t inputs[3]; int amounts[3]; float craft_time; };
flecs::entity IronPlate = world.entity("IronPlate").set(StackSize{100});
flecs::entity Gear      = world.entity("Gear").set(Recipe{{IronPlate.id()}, {2}, 1.0f});
```

Because they are few and long-lived, definition entities are also good pair targets: `(Stores, IronPlate)`, `(Produces, Gear)`.

## Graphs

- **Small static graphs** between definition entities (tech tree prerequisites, recipe inputs): pairs are fine and queryable; `Traversable`/`Transitive` add graph queries.
- **Large or dynamic graphs** (navigation mesh, road network, social network of thousands of NPCs): adjacency data in components or an external structure. A fragmenting pair per edge gives every node its own table.

## Bad schemas at a glance

| Schema                                                                                  | Why it hurts                                            | Replace with                                |
| --------------------------------------------------------------------------------------- | ------------------------------------------------------- | ------------------------------------------- |
| Fragmenting pair whose targets are runtime gameplay entities                            | table per target; moves on change; table churn on death | id in a component, or `DontFragment` pair   |
| `ChildOf` children on a prefab spawned many times                                       | tables per instance                                     | `flecs::Parent` children                    |
| Thousands of children under a `Parent`-storage parent with frequent single deletes      | O(n) per delete                                         | `ChildOf`                                   |
| Tag added and removed every frame on many entities                                      | constant table moves                                    | field, `CanToggle`, or `DontFragment`       |
| Entity per event, or tag to trigger an observer                                         | structural churn; unreliable ordering                   | buffer in a singleton                       |
| Per-instance copies of constant tuning data                                             | memory, and no single place to rebalance                | `Inherit` on the prefab                     |
| Mutable state marked `Inherit`                                                          | writes go to the prefab and affect all instances        | default copy                                |
| One fat component per entity kind                                                       | cache waste, no reuse, refactors                        | small components, static/dynamic split      |
| Pointers to components stored in components                                             | dangle after any table change                           | entity id, `flecs::ref<T>`                  |
| One parent entity per logical group that changes at runtime (squad as `ChildOf` parent) | many small parents; table move on regroup               | `DontFragment` pair or field                |
| `optional()` / `or_()` over `DontFragment` ids; `!`/`                                   |                                                         | `over`ChildOf`with`Parent`-storage children | silently wrong query results | restructure the query |
| Mixed `ChildOf` and `Parent` children in one prefab                                     | `ChildOf` children dropped on instantiation             | one storage per prefab tree                 |
