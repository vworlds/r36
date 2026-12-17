# Design process: from a game feature to a Flecs schema

Follow these steps when adding a feature or laying out a new game. Each step names the file with the detail.

## Step 1. List the things and the facts

Write down, in plain words:

- the **kinds of thing** involved (units, items, projectiles, tiles, abilities, teams)
- for each, the **facts** it carries (numbers, flags, handles)
- the **links** between things (belongs to, targets, is part of, is inside, is a kind of)
- the **processes** that happen every frame or on events (move, think, attack, expire, render)

Do not write any struct yet.

## Step 2. Classify every fact

For each fact answer the four questions from [mental-model.md](mental-model.md): how many entities have it, how often does it change structurally, who reads it with what, does anything select entities by it. Then:

| The fact is...                             | It becomes                                                    | Detail                                                             |
| ------------------------------------------ | ------------------------------------------------------------- | ------------------------------------------------------------------ |
| a value, same for every entity of a kind   | component on the **prefab**, `Inherit`                        | [schema/prefabs.md](schema/prefabs.md)                             |
| a value, per entity                        | field in a small component (default copy)                     | [components/design.md](components/design.md)                       |
| "is an X", stable, selected by systems     | tag, or implied by a data component                           | [components/design.md](components/design.md)                       |
| one-of-N state selected by systems         | enum pair (or `DontFragment`+`Exclusive` if it changes often) | [schema/patterns.md](schema/patterns.md#per-entity-state-machine)  |
| a flag that flips often                    | `bool` field or `CanToggle`                                   | [components/traits.md](components/traits.md)                       |
| a flag few entities have at a time         | `DontFragment` tag                                            | [components/traits.md](components/traits.md)                       |
| global, one instance                       | singleton                                                     | [components/design.md](components/design.md#singletons)            |
| a handle to something outside the ECS      | spec + handle components, bridged by observers                | [architecture/integration.md](architecture/integration.md)         |
| a transient occurrence (hit, click, sound) | entry in a per-frame buffer singleton                         | [systems/observers-and-events.md](systems/observers-and-events.md) |

## Step 3. Classify every link

Run each link through the procedure in [schema/choosing-a-link.md](schema/choosing-a-link.md). The short form:

| Link                                                                                | Default                                 |
| ----------------------------------------------------------------------------------- | --------------------------------------- |
| only the holder reads it                                                            | entity id in a component + `is_alive()` |
| part-of, with lifetime and transform; many owners                                   | `flecs::Parent` child (from a prefab)   |
| member of one of a few big containers (level, category)                             | `ChildOf`                               |
| category from a small fixed set, selected by queries                                | fragmenting pair, `Exclusive`           |
| points at one of many runtime entities **and** needs reverse lookup or auto-cleanup | `DontFragment` pair                     |
| "is a kind of"                                                                      | prefab `IsA`                            |
| spatial                                                                             | external index in a singleton           |

Then check the result against "Bad schemas at a glance" in [schema/patterns.md](schema/patterns.md#bad-schemas-at-a-glance).

## Step 4. Group facts into components

- One purpose per component; split static from dynamic; split by which systems read together.
- Check each against "What must not be in a component" in [components/design.md](components/design.md).
- Decide traits now (`Inherit`, `Singleton`, `DontFragment`, `Exclusive`, `CanToggle`, `With`, cleanup). They cannot be changed after first use.

## Step 5. Define prefabs

One prefab per kind; variants by `is_a`; parts as `flecs::Parent` children only where a part needs identity. [schema/prefabs.md](schema/prefabs.md).

## Step 6. Turn processes into systems

For each process write the seven-line header from [systems/writing-systems.md](systems/writing-systems.md#template-for-a-new-system): purpose, reads, writes, selects, structure, phase, frequency. Then:

- If a system affects other entities, route it through an event buffer or an intent component rather than writing their data directly.
- If a later system in the same frame must see a spawn, add or delete, either add `.write<T>()` to the producer or accept a one-frame delay, and write down which. [systems/commands-and-staging.md](systems/commands-and-staging.md).
- Assign phases by data flow: input → intent → simulate → detect → resolve → present. [systems/pipeline.md](systems/pipeline.md).
- Reactions to components appearing or disappearing: hook if it is the component's own contract, observer if another module reacts. Everything recurring is a system.

## Step 7. Place it in modules

Register components with traits, then observers, then systems, in a module constructor. Import all modules before creating entities. [architecture/modules.md](architecture/modules.md).

## Step 8. Check against the rules, then measure

Read [rules.md](rules.md) once against the design. With a representative number of entities, look at tables matched per hot system and table churn per frame. [architecture/tooling.md](architecture/tooling.md#measuring-a-schema).

## Worked example: tower defence turret

**Things and facts.** Turret: position, range, fire interval, time until next shot, current target, team, a rotating head, a mesh. Enemy: position, velocity, health, max health, team. Bullet: position, velocity, damage, lifetime, who fired it.

**Facts classified.**

| Fact                                                              | Decision                                                                                                  |
| ----------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------- |
| range, fire interval, damage, max health, speed, mesh             | static → `Range`, `FireInterval`, `Damage`, `MaxHealth`, `Speed`, `MeshHandle`, all `Inherit`, on prefabs |
| position, velocity, health, fire timer, lifetime                  | per instance → `Position`, `Velocity`, `Health`, `FireTimer`, `Lifetime`                                  |
| team (2 teams, queries select by it)                              | `(Team, Red                                                                                               | Blue)`, `Exclusive`, fragmenting |
| turret's current target (only the turret reads it; changes often) | `Target{entity_t}` + alive check                                                                          |
| bullet's shooter (read once on hit)                               | `Shooter{entity_t}`                                                                                       |
| turret head (own transform, rotates)                              | `flecs::Parent` child `Head` on the `Turret` prefab; id cached in `TurretParts{head}` at spawn            |
| "enemies near this turret"                                        | spatial grid singleton, rebuilt in `PreUpdate`                                                            |
| a hit                                                             | `HitEvents` buffer singleton                                                                              |
| all bullets, all enemies of the level                             | `ChildOf` buckets under the level root                                                                    |

**Systems.**

| System                | Phase        | Reads                                      | Writes          | Structure                                |
| --------------------- | ------------ | ------------------------------------------ | --------------- | ---------------------------------------- |
| `BuildGrid`           | `PreUpdate`  | `Position`, `Team` of enemies              | `SpatialGrid`   |                                          |
| `AcquireTarget`       | `PreUpdate`  | `Position`, `Range`, `SpatialGrid`         | `Target`        |                                          |
| `AimHead`             | `OnUpdate`   | `Target`, `TurretParts`, target `Position` | head `LocalRot` |                                          |
| `Fire`                | `OnUpdate`   | `Target`, `FireInterval`, `Position`       | `FireTimer`     | spawns bullets; one-frame delay accepted |
| `Move`                | `OnUpdate`   | `Velocity`                                 | `Position`      |                                          |
| `DetectHits`          | `OnValidate` | bullet `Position`, `Damage`, `SpatialGrid` | `HitEvents`     | deletes bullets                          |
| `ApplyHits`           | `PostUpdate` | `HitEvents`                                | `Health`        | deletes dead enemies                     |
| `Expire`              | `PostUpdate` |                                            | `Lifetime`      | deletes expired bullets                  |
| `PropagateTransforms` | `PreStore`   | `LocalPos`, parent `WorldPos`              | `WorldPos`      |                                          |
| `Extract`             | `PreStore`   | `WorldPos`, `MeshHandle`                   | render buffer   |                                          |

**Checks.** No fragmenting pair has runtime targets. Prefab children use `Parent`. No tag flips per frame. Static data is inherited and read as `const`. Cross-entity effects go through `HitEvents`. Nothing depends on same-frame visibility of spawns.
