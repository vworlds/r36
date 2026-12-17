# Flecs game design guide for agents

How to design and write a C++ game on **Flecs 4.2.0**: components, entity/relationship schemas, prefabs, systems, and when each feature should and should not be used.

This guide is written for coding agents. Do not read it end to end. Read the two "always" files, then open only the file that matches the task.

## Always read

| File                               | Why                                                                | Size  |
| ---------------------------------- | ------------------------------------------------------------------ | ----- |
| [rules.md](rules.md)               | 40 rules with links; the checklist for any Flecs code you write    | short |
| [mental-model.md](mental-model.md) | what things cost and why; the four questions behind every decision | short |

## Read for the task at hand

| You are about to...                                                                                                     | Read                                                               |
| ----------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------ |
| design a new feature or a whole game schema                                                                             | [design-process.md](design-process.md)                             |
| define or change a component; decide what goes in it                                                                    | [components/design.md](components/design.md)                       |
| call `set`/`get`/`ensure`/`assign`, use hooks, enums, refs, handle checks                                               | [components/api.md](components/api.md)                             |
| pick or apply a trait (`DontFragment`, `Sparse`, `CanToggle`, `Exclusive`, `Inherit`, cleanup...)                       | [components/traits.md](components/traits.md)                       |
| connect two entities in any way                                                                                         | [schema/choosing-a-link.md](schema/choosing-a-link.md)             |
| declare or query a relationship (pair)                                                                                  | [schema/relationships.md](schema/relationships.md)                 |
| build a parent/child structure or a transform system                                                                    | [schema/hierarchies.md](schema/hierarchies.md)                     |
| create prefabs, variants, part trees, spawn instances                                                                   | [schema/prefabs.md](schema/prefabs.md)                             |
| model a concrete concept: state machine, inventory, teams, targeting, events, timers, status effects, spatial lookup... | [schema/patterns.md](schema/patterns.md)                           |
| write a system                                                                                                          | [systems/writing-systems.md](systems/writing-systems.md)           |
| add, remove, spawn or delete inside a system; anything "deferred"                                                       | [systems/commands-and-staging.md](systems/commands-and-staging.md) |
| order systems, choose phases, fixed timestep, timers, main loop                                                         | [systems/pipeline.md](systems/pipeline.md)                         |
| create a standalone query; caching, variables, grouping, sorting, change detection                                      | [systems/queries.md](systems/queries.md)                           |
| react to something: observer, hook, event buffer, custom event                                                          | [systems/observers-and-events.md](systems/observers-and-events.md) |
| make systems multithreaded                                                                                              | [systems/multithreading.md](systems/multithreading.md)             |
| lay out modules and files                                                                                               | [architecture/modules.md](architecture/modules.md)                 |
| connect rendering, physics, input, UI, saves or networking                                                              | [architecture/integration.md](architecture/integration.md)         |
| profile a schema, use the explorer, reflection, Flecs script, build flags                                               | [architecture/tooling.md](architecture/tooling.md)                 |
| adapt code from an example, a tutorial, or memory of older Flecs                                                        | [reference/stale-api.md](reference/stale-api.md)                   |
| reconcile this guide with the official docs                                                                             | [reference/doc-errata.md](reference/doc-errata.md)                 |
| judge how reliable a source or this guide is                                                                            | [reference/sources.md](reference/sources.md)                       |
| start from working code                                                                                                 | [examples/skeleton.cpp](examples/skeleton.cpp)                     |

## Fast answers

| Question                                    | Answer                                                                                                                                                           |
| ------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Field, tag or pair?                         | Field unless a query must select by it. → [components/design.md](components/design.md)                                                                           |
| How do I point at another entity?           | Entity id in a component + `is_alive()`, unless reverse lookup or auto-cleanup is needed. → [schema/choosing-a-link.md](schema/choosing-a-link.md)               |
| `ChildOf` or `flecs::Parent`?               | Few parents with many children: `ChildOf`. Many parents with few children, and all prefab trees: `Parent`. → [schema/hierarchies.md](schema/hierarchies.md)      |
| Are prefab components shared?               | No. Copied by default; shared only with `(OnInstantiate, Inherit)`. → [schema/prefabs.md](schema/prefabs.md)                                                     |
| How do I defer in 4.2?                      | You do not call anything. Handles from the iterator queue; other handles need `.stage(it)`. → [systems/commands-and-staging.md](systems/commands-and-staging.md) |
| When does my spawned entity become visible? | End of frame, unless the spawning system declares `.write<T>()`.                                                                                                 |
| Observer or system?                         | System, unless it is a lifecycle reaction or a rare event. → [systems/observers-and-events.md](systems/observers-and-events.md)                                  |
| How do I send gameplay events?              | `std::vector` in a singleton, filled by producers, drained by one system.                                                                                        |
| Is `world.query<T>()` cached?               | No. → [systems/queries.md](systems/queries.md)                                                                                                                   |
| When is `DontFragment` right?               | Sparse markers and relationships with many runtime targets. Never for hot-loop data; never with `optional`/`or`. → [components/traits.md](components/traits.md)  |

## Layout

```
guide/
  README.md               this index
  rules.md                the rules, each linked to its reasoning
  mental-model.md         cost model and the four questions
  design-process.md       step-by-step: feature → schema → systems, with a worked example
  components/
    design.md             granularity, static/dynamic split, what may and may not be in a component, singletons
    api.md                exact semantics of set/get/assign/ensure, hooks, enums, refs, liveness
    traits.md             every trait: what it does, cost, restrictions, when to use
  schema/
    choosing-a-link.md    decision procedure for entity-to-entity links
    relationships.md      pairs: declaring, querying, data, cleanup, costs
    hierarchies.md        ChildOf vs Parent, transforms
    prefabs.md            instancing policies, variants, part trees, slots
    patterns.md           good and bad schemas for common game concepts
  systems/
    writing-systems.md    how to write a system
    commands-and-staging.md   structural changes inside systems (4.2 model)
    pipeline.md           phases, ordering, fixed timestep, timers
    queries.md            caching, terms, variables, grouping, sorting, change detection
    observers-and-events.md   hooks, observers, event buffers, custom events
    multithreading.md
  architecture/
    modules.md            module pattern and project layout
    integration.md        rendering, physics, input, UI, saves, networking
    tooling.md            explorer, statistics, reflection, script, build flags
  reference/
    stale-api.md          old API → 4.2 API
    doc-errata.md         where official docs and examples are wrong for 4.2
    sources.md            evidence, evaluation of references, corrections to handbook.md
  examples/
    skeleton.cpp          compiled and run: module, phases, fixed-step pipeline, resource bridge, event buffer, spawn/despawn
```

## Scope and status

- **Version**: Flecs v4.2.0, C++17 API. Facts were checked against the source at that tag; behaviour that matters for design was confirmed by compiling and running tests. Method and limits: [reference/sources.md](reference/sources.md).
- **Not covered**: the C API, Flecs internals beyond what design decisions need, engine-specific integration.
- **When this guide and the official docs disagree**, check [reference/doc-errata.md](reference/doc-errata.md) first; the disagreement is probably listed with its evidence.
- **When upgrading Flecs**, re-verify [systems/commands-and-staging.md](systems/commands-and-staging.md), [schema/hierarchies.md](schema/hierarchies.md) and the "silently wrong results" items in [rules.md](rules.md); they describe behaviour that is new or marked temporary in 4.2.

Building the example:

```
gcc -c -std=gnu99 distr/flecs.c -o flecs.o
g++ -std=c++17 -Idistr guide/examples/skeleton.cpp flecs.o -lpthread -o skeleton
```
