# Sources and how far to trust them

How this guide was produced, what each reference is worth, and where `handbook.md` (the research document this guide started from) was corrected.

## Method

- Baseline: the Flecs repository at tag **v4.2.0**. Facts were taken from source (`src/`, `include/`), then from `docs/`, in that order of trust.
- Behavioural claims that matter for design were checked by compiling test programs against `distr/flecs.c` and `distr/flecs.h` (debug build) and running them. The code blocks in this guide were compiled against 4.2.0 and most were run; the exceptions are fragments that are visibly sketches (bodies elided with comments) and the app-addon one-liner.
- Performance numbers come from one machine with small components. Use them as ratios only.
- The 4.1 → 4.2 changes were taken from `git log v4.1.6..v4.2.0`, because the migration guide does not cover them.
- External repositories were read, not built.

Statements in the guide are of three kinds: Flecs behaviour (verified as above), quotes from the official docs (attributed in the text), and design guidance (phrased as recommendations, with the mechanism that motivates them).

## Reference repositories

| Source                                             | What it is                                             | Value                                                                       | Caveats                                                                                                                                                                                    |
| -------------------------------------------------- | ------------------------------------------------------ | --------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| Flecs `src/`, `include/`                           | the implementation                                     | definitive                                                                  |                                                                                                                                                                                            |
| Flecs `docs/*.md`                                  | manuals                                                | high                                                                        | lags the code in places: [doc-errata.md](doc-errata.md)                                                                                                                                    |
| Flecs `examples/cpp`                               | small focused examples, current for 4.2                | high for API usage                                                          | some comments are v3-era; each shows one feature, not architecture                                                                                                                         |
| Flecs `docs/DesignWithFlecs.md`                    | the author's design opinions                           | high                                                                        | explicitly "an opinionated document"; two statements are imprecise (system order, `in` and sync points)                                                                                    |
| `SanderMertens/flecs-games`                        | five games by the Flecs author, C + Flecs script, 2026 | **best modelling reference available**; valid 4.2-era usage                 | C API; cannot be built (depends on a private engine); single-author style                                                                                                                  |
| `SanderMertens/tower_defense`                      | the only complete public C++ game                      | good for prefab/typed-prefab/spatial-query patterns                         | targets 4.1.1 and does not work on 4.2 unmodified; contains bugs (wrong member in a reflection registration, null dereference of an optional component, leaked raw pointer in a component) |
| `flecs-hub/flecs-game` + transform/physics modules | reusable C modules                                     | good for module split, cascade transform system, bridge systems             | 4.0/4.1-era; `$` singleton syntax invalid on 4.2; README lists world-cell partitioning that is not in the code; one particle system has an indexing bug                                    |
| `SanderMertens/flecs_not_for_dummies`              | 2022 slide deck                                        | concepts: relationships, hierarchies, prefabs, singletons, CPU cache basics | v3 API throughout; no code; announced state-machine section has no slides; "multithreading" content is CPU false sharing only                                                              |
| `ConfettiFX/The-Forge`                             | rendering framework that vendors Flecs                 | negligible for design                                                       | the ECS unit test was removed from the repository in 2024; it was a sprite benchmark on the v3 C API with five flat components and no relationships, prefabs, hierarchies or observers     |
| `SanderMertens/ecs_pong`                           | 2019 demo                                              | none                                                                        | Flecs v1 API                                                                                                                                                                               |
| Commercial titles listed in the Flecs README       | adoption evidence                                      | shows Flecs ships games                                                     | no source available; nothing can be inferred about their schemas                                                                                                                           |

### What the first-party games actually do

Observed across `flecs-games` and `tower_defense`, and reflected in this guide's recommendations:

- Content (prefabs, scenes, tuning) in script; types and logic in code.
- Many small components of one to three scalars; static tuning marked `Inherit` on prefabs, mutable state separate.
- Entity links are almost always an entity id in a component guarded by an alive check. Custom relationships are rare: game state, a spatial-filter pair, one data-carrying request relationship.
- Game state as an exclusive pair on a singleton, used as a system term.
- `ChildOf` bucket parents per category with `delete_with` for reset; `Parent` storage for prefab part trees.
- Auxiliary queries and spatial grids created once and kept in singletons; spatial lookup done outside Flecs.
- Observers only for index maintenance, generators and UI/custom events.
- Almost every system in `OnUpdate`, ordered by registration within one module.

Things **no** examined example does, which should therefore not be presented as common practice: custom pipelines or custom phases, multithreaded gameplay systems, Flecs timers beyond a single `.interval()`, relationship-heavy modelling such as inventories or faction graphs as pairs. The guide covers those from the source and docs, and says where it is extrapolating.

Things the examples do that the guide advises against at scale: relying on registration order across many systems without phases, large "context" singletons holding dozens of handles, name lookups to find prefab parts, mutating other entities through raw pointers inside systems (safe only single-threaded), entity-per-particle.

## Corrections to `handbook.md`

The handbook's overall thesis (choose storage deliberately; fragmentation matters more than component count) holds. These specific points were wrong, imprecise or missing:

| Handbook                                                                                                      | Finding                                                                                                                                                                  |
| ------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| Code uses or implies `world.defer_*`, `entity::mut`, staged `it.world()`; "systems defer automatically"       | 4.2 has no deferred mode on the world. The handle decides. This is the largest practical change and the handbook only mentions it in passing.                            |
| `Parent` hierarchy is new in 4.2                                                                              | Introduced in 4.1.5; 4.2 hardened it and made it the basis for prefab slots and script prefabs.                                                                          |
| Prefab section implies sharing is the norm and tells readers not to "rely on accidental defaults"             | The default is well-defined: **copy**. Sharing requires `(OnInstantiate, Inherit)`.                                                                                      |
| `CanToggle` "avoids archetype moves"                                                                          | The first toggle per entity is a table move.                                                                                                                             |
| Read/write declarations (`const`) drive sync points                                                           | Only `.write<T>()`/`.read<T>()` declarations do. By default there is one merge per frame.                                                                                |
| Phase list `OnStart … OnStore`                                                                                | `PreFrame` and `PostFrame` also exist.                                                                                                                                   |
| Custom phases presented as the way to order features                                                          | They can tie with builtin phases and interleave. No examined game uses them.                                                                                             |
| `QueryCacheAuto` as an explicit choice for hot queries                                                        | Reasonable, but systems already do this; `QueryCacheAll` is frequently unusable; standalone queries are uncached by default; anonymous cached queries need `destruct()`. |
| `DontFragment` restrictions listed as "some monitor behaviour, target_for, logical operators..."              | `Optional` and `Or` on DontFragment ids produce wrong results silently. Also: DontFragment is not faster per operation; its benefit is zero table creation.              |
| `set_task_threads` "integrates with a job system"                                                             | It borrows `n-1` blocking tasks per frame through thread-style callbacks.                                                                                                |
| Multithreading recommended for wide systems                                                                   | Correct in principle; missing that entity creation is forbidden in multithreaded systems and that no examined game uses them.                                            |
| The Forge is "the strongest open-source production-framework example" with a "dedicated ECS unit test"        | The test no longer exists in the repository and was a v3 C-API sprite benchmark. It is not an architecture reference.                                                    |
| `flecs-game` includes world-cell partitioning                                                                 | Only in the README.                                                                                                                                                      |
| `flecs_not_for_dummies` covers state machines and multithreading                                              | It does not (no state-machine slides; only CPU false sharing).                                                                                                           |
| Serialization: reflection/JSON "valuable for ... development saves"                                           | True, with a trap: components without reflection load back uninitialised; there is no binary format or save facility.                                                    |
| Inventory and AI sections lean toward relationships with caveats                                              | The first-party code uses plain entity ids in components for nearly all such links. The guide makes that the default and relationships the justified exception.          |
| "Per-frame temporary event stream → explicit queue"                                                           | Confirmed; the observer manual says so in stronger terms.                                                                                                                |
| Removal list for 4.2 (`ecs_set_with`, `ECS_ENTITY`, `ECS_PREFAB`, `SlotOf`, `Override`→`Copy`, `mut`→`stage`) | All confirmed from the commit history. Additional removals the handbook missed: `scoped_world`, `.singleton()`, `Union`, old script variable syntax, `world.with`.       |
| ref is "3–5× faster"                                                                                          | That is the header's wording; about 3x measured.                                                                                                                         |
| "hundreds of thousands of tables"                                                                             | Quoted from the relationships manual, which adds the fragmentation caveat in the next sentence.                                                                          |

Handbook references to release notes, the Medium article on 4.2, Steam pages and benchmark claims by third parties were not used as evidence for anything in this guide.

## Not verified

- Behaviour of release builds for the misuse cases that assert in debug.
- `DontFragment` combined with transitivity or component inheritance.
- Whether `it.changed()` accounts for a parent field matched through `up`.
- Break-even entity counts for multithreaded systems (the docs give none).
- Metrics and alerts addon usage beyond reading their headers.
- Any quantitative effect of the 4.2 query optimisations.
