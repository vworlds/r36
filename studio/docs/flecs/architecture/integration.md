# Integrating rendering, physics, input, saves and networking

Flecs is the game's data model and scheduler. It is not a renderer, physics engine, serialisation format or replication protocol. This file gives the boundary pattern for each. Unless a line cites Flecs behaviour, it is design guidance rather than a Flecs requirement.

## The general boundary

For every external system:

1. The ECS holds **small, plain components**: a _spec_ the game sets (what it wants) and a _handle_ the bridge owns (an id into the external system).
2. **Lifecycle** is bridged by observers or hooks: `OnSet(Spec)` creates the external object and stores the handle; `on_remove`/`OnRemove(Handle)` destroys it. Removal also fires on entity deletion and world teardown, so nothing leaks.
3. **Per-frame data flow** is done by systems in a fixed phase: one copying ECS state in, one copying results out.
4. The external system's own objects, pointers and internal state never live in components.
5. The external system outlives the `flecs::world`, because removal hooks call into it during world destruction.

A compiled example of steps 1-3 is in [../examples/skeleton.cpp](../examples/skeleton.cpp).

## Rendering

Components: `WorldTransform`, `MeshHandle`, `MaterialHandle` (both `Inherit`, on prefabs), `Bounds`, `RenderLayer`, optionally `Visible` as a `CanToggle` component or a culling result buffer.

Flow, late in the frame:

```
PreStore:  transform propagation → culling → extraction (ECS → flat arrays of draw items)
OnStore:   submit to the renderer
```

- Extraction is one or a few systems that copy what the renderer needs into its own frame buffers. The renderer then never queries the ECS.
- Draw-order sorting belongs on the extracted array, not on a Flecs `order_by` query over moving entities.
- Visual-only particles are not entities: [../schema/patterns.md](../schema/patterns.md#projectiles-and-particles).
- The alternative used by the first-party games and by The Forge's old sample: run a query after `world.progress()` returns and feed the renderer from it. Equally valid, and keeps the renderer out of the pipeline.

## Physics

Components: `BodySpec`/`ColliderSpec` (shape, mass; usually `Inherit` on prefabs), `BodyHandle` (id), `Velocity`, transforms.

- Decide **one authority per body per step**. Dynamic bodies: physics writes the transform, gameplay writes forces and velocity targets. Kinematic bodies: gameplay writes the transform, physics reads it. Two systems writing the same transform in one frame is the classic bug.
- Flow for a fixed-step engine: gameplay → push kinematic transforms and forces → step → read back dynamic transforms and contact events. Run this group in the fixed-timestep pipeline ([../systems/pipeline.md](../systems/pipeline.md#fixed-timestep)).
- Contacts come back as a list: translate body ids to entities and append to an event buffer singleton. Store the entity id in the physics body's user data to make that translation direct.
- Mark `BodyHandle` `Sparse` only if the engine needs a stable address to it. An id does not.
- The `flecs-systems-physics` hub module is movement integration plus range queries. It is not a physics engine.

## Input

- One system in `OnLoad` samples the device layer into an `Input` singleton (snapshot of this frame).
- One system in `PostLoad` maps it to **intent components** on controlled entities (`MoveIntent{dir}`, `FireIntent{}`), or to a small action-event buffer.
- Gameplay systems read intents and never touch the device layer. AI writes the same intent components, so players and bots share the downstream systems.

## UI

Immediate-mode UI: a system in `OnStore` reads components and singletons and draws. Retained UI: widgets are entities (`Parent` storage, ordered children), and clicks are custom events on the widget entity ([../systems/observers-and-events.md](../systems/observers-and-events.md#custom-events)).

## Saving and loading

Facts about Flecs 4.2:

- There is **no built-in save-game or binary serialisation facility**. Snapshots were removed in v4. What exists is JSON (`world.to_json()`, `world.from_json()`, `entity.to_json()`, `query.to_json()`) driven by reflection data.
- A component serialises only if its members are registered for reflection. **A component without reflection is written as `null` and, on load, is added uninitialised.** There is no "do not serialise" trait.
- Entities are identified by name/path in JSON; entity-typed members and pair targets are written as paths, so referenced entities need names to round-trip.
- The component and its module must be registered under the same path before loading.

Guidance:

- Define the save explicitly. Tag saved entities (`Persistent`) and serialise a query over them, with a `component_filter` on the JSON descriptor that admits only save-relevant components. Or write your own format using the reflection cursor/serialiser API.
- Never save handles, pointers, queries, refs or frame buffers. Save specs; the bridge observers recreate handles when specs are set on load.
- Save references between entities as stable ids of your own (`SaveId{uint64_t}`) or as names, not raw entity ids, unless you also control id allocation.
- Version the save format independently of C++ struct layout.
- JSON is fine for development saves, tooling and small games. For large worlds or frequent autosaves, write a compact format.

## Networking

Flecs provides no replication. Useful primitives:

- **Entity ranges** partition the id space so server and clients do not collide: `world.range_new(min, max)` then `world.range_set(range)`. Exhausting a range asserts.
- `world.make_alive(id)` makes a specific id alive (for mirroring server ids). It fails if that index is alive with a different generation.
- When instantiating a prefab tree, Flecs tries to give instance children ids at the same offsets from the instance root as the prefab children have from the prefab root (per a source comment, for stable ids across networked applications). Treat it as a convenience, not a guarantee.

Guidance:

- Give replicated entities a `NetId{uint32_t}` and keep a map from it to the local entity. Do not put raw local entity ids on the wire unless both sides allocate from agreed ranges.
- Replicate specs and state components, not handles. Mark replicated entities with a tag and build snapshots from a cached query in `OnStore`; apply received state in `OnLoad`.
- Use a compact binary delta format; JSON is for debugging.
- For deterministic lockstep, Flecs gives no ordering guarantee for observers or for events across entities, and iteration order follows table layout. Keep simulation in systems with explicit buffers, run with a constant delta, and do not let correctness depend on observer order.

## Scenes and content loading

- All registration (modules) first, then content, then the loop.
- Level content goes under a level root so unload is one `delete_with(ChildOf, level)`.
- Prefabs are long-lived definitions outside any level root. Do not delete a prefab while instances exist: they survive but lose all inherited components.
