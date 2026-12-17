# vphysics guide

How a game gives Flecs entities Box2D bodies, reads contacts and queries the world through vphysics.

vphysics uses Box2D v3.2.0 directly. It adds only what Box2D cannot know about Flecs: who owns each Box2D
object, when the world steps, and which entity an event or query hit names. Game logic computes in double
precision and Box2D in float (`vphysics::Vec2 { double }`): this library is the boundary, its public headers
speak only `Vec2` and `double`, and every value crosses in one place (`src/box2d_bridge.h`). Units are Box2D's:
metres, seconds, kilograms, radians. A game that draws in pixels converts at its own boundary (Box2D works best
with moving objects of 0.1 to 10 m).

**Rounding rule.** A Box2D float widened to `double` is exact: every pose, velocity and query result read back
is exactly the value Box2D holds. A `double` narrowed to `float` rounds to nearest.

## The world and the tick

Import `vphysics::Module` once per Flecs world. It registers the data-only `vphysics::Components` module,
creates that world's Box2D world and registers three systems in `OnValidate`:

| System                 | Work                                                                                  |
| ---------------------- | ------------------------------------------------------------------------------------- |
| `SettlePhysicsHandles` | Destroys bodies and joints created in an earlier frame whose entity never got them.   |
| `StepPhysics`          | `b2World_Step` with the frame's delta, `Settings::gravity` and `Settings::sub_steps`. |
| `PublishPhysics`       | Writes `Motion` of the bodies Box2D moved and fills the `StepEvents` scratch.         |

So within a tick: gameplay creates bodies and applies forces in `OnUpdate`, the world steps in `OnValidate`,
and reactions read this step's events in `PostUpdate` or later.

Step the Flecs world with a fixed delta (`world.progress(1.0 / 60)`): Box2D is deterministic for the same
steps, and a fixed step keeps it so.

**Settings.** The `vphysics::Settings` singleton holds the gravity (m/s², default none) and the solver
sub-steps (default 4). Set it at any time; the next step uses it:

```cpp
world.import<vphysics::Module>();
world.set(vphysics::Settings{.gravity = {0.0, 9.8}});   // y down, as on a screen
```

## Giving an entity a body

Call `create_body(entity, def)` with a `BodyDef`, then add shapes with `add_circle`, `add_box`, `add_capsule`,
`add_polygon` or `add_chain`. The returned `Shape` names one shape of the body, so events and queries can tell a hull from a
pickup sensor. The body owns its shapes; deleting the entity, or removing `Body`, frees body and shapes
(`PhysicsOwnership.DeletingTheEntityFreesItsBodyAndShapes`).

```cpp
vphysics::create_body(player, {.type = vphysics::BodyType::DYNAMIC,
                               .position = spawn,
                               .linear_damping = 0.5,
                               .fixed_rotation = true});    // characters stay upright
const vphysics::Shape feet = vphysics::add_circle(
    player, {.filter = {.category = CAT_PLAYER, .mask = CAT_WALL | CAT_ENEMY}, .contact_events = true}, 0.4);
```

A capsule (a segment rounded by a radius) is the usual shape for a character that walks over boxes or tiles:
it slides over their seams without catching.

`BodyDef` also carries `gravity_scale` (0: floats, 2: falls twice as fast) and `bullet` (continuous collision
against other dynamic bodies, for small fast things).

`add_chain(entity, def, points)` creates only closed, one-sided loops with at least four body-frame points.
The last point connects to the first; do not repeat the first point or supply ghost vertices.
Counter-clockwise winding (x towards y) blocks bodies outside the loop. Open chains are not supported. Capture
and restore preserve the closing edge.

Inside a system the components arrive at the merge, yet the body is usable at once by every function here,
which finds a body whose `Body` is still queued. If the entity dies before that, the next frame destroys the
orphaned body (`PhysicsOwnership.BodyOfAnEntityDeletedBeforeItsCommandMergesIsFreedNextFrame`). Creating a
body again replaces the previous one (`PhysicsOwnership.RecreatingABodyFreesThePreviousOne`).

Joints are entities. `create_distance_joint(joint, a, b, def)` and `create_filter_joint(joint, a, b)` give
`joint` a `Joint` handle and the pairs `(JointBodyA, a)` and `(JointBodyB, b)`, which delete the joint entity
with either body (`PhysicsJoints.JointEntityDiesWithEitherBodyAndFreesItsJoint`). Both bodies must already
exist. A distance joint is a rod or a spring (towing, ropes); a filter joint stops two bodies colliding.

Collision categories are the game's own bits (`categories.h` has only `CAT_ALL`); a shape's filter is
`{category, mask}`, and two shapes touch when each one's category is in the other's mask.

### Mass centre

Box2D computes polygon mass centres in single precision; a shape symmetric about the origin can acquire a
nanometre-scale offset that makes resting bodies drift and spin under symmetric constraints. After each
shape-derived mass change, vphysics snaps a mass centre within `8 × 2^-23 × extent` of the body origin to
exactly zero, preserving mass and rotational inertia (`extent` is half the largest dimension of the body's
world bounds). Real offsets outside this threshold remain unchanged. Body-type changes use Box2D's own mass
recomputation without a second correction.

## Moving bodies

- **Forces, torques and impulses:** `apply_force`, `apply_torque`, `apply_impulse` and
  `apply_angular_impulse`. Box2D clears forces after each step, so a thruster applies its force every tick
  from `OnUpdate` (`PhysicsBodies.ForceFromOnUpdateActsInTheSameFrame`); an impulse changes the velocity at
  once (`PhysicsBodies.ImpulseChangesVelocityByImpulseOverMass`). Exactly zero loads are no-ops and never
  wake a sleeping body, so idle controls do not restart a settled body's simulation.
- **Spawn placement and teleports that set the angle:** `set_pose(entity, position, angle)`. It moves the
  body, rebuilds its rotation with `b2MakeRot`, updates `Motion` at once (Box2D's float pose) and lists the
  entity in the next `StepEvents::moved`.
- **Wrap-around and pushes:** `set_position(entity, position)`. It moves the body and keeps its own `b2Rot`.
  Passing `Motion`'s angle back to `set_pose` is not a no-op: `b2MakeRot` does not round-trip a body's
  rotation, and a wrapped body would turn by about 1e-3 rad
  (`PhysicsBodies.SetPositionKeepsTheBodysExactRotation`).
- **Velocity:** `set_velocity(entity, velocity, angular_velocity)`, likewise.
- **Damping and body type:** `set_damping` and `set_body_type` (freeze something as `STATIC`, release it as
  `DYNAMIC`).

Angles are radians counter-clockwise from +x (x towards y); a positive torque turns counter-clockwise
(`PhysicsHandedness.*`). With y pointing down, as on a screen, that is clockwise on the screen, which is the
direction raylib and most 2D engines rotate sprites.

## Reading the simulation

A module that only reads physics data (`Motion`, `StepEvents`) can import `vphysics::Components` and skip the
Box2D world and step systems.

- **Pose and velocity:** read `Motion`. The step writes it only for bodies Box2D moved, from its move events;
  `StepEvents::moved` lists those entities (and those written by `set_pose` or `set_velocity`). A sleeping or
  static body is not listed (`PhysicsBodies.OnlyMovedBodiesArePublished`), and a body that falls asleep is
  published once more with zero velocity (`PhysicsBodies.SleepingBodyIsPublishedUntilItSleeps`). Code that
  mirrors poses elsewhere (drawing, networking) walks this list, never every body.
- **Events:** read the `StepEvents` singleton from `PostUpdate` on. It holds this step's `contact_begin`,
  `contact_end`, `hits`, `sensor_begin` and `sensor_end`; each entry names both entities (ids resolved at
  publication; check `is_alive`) and both `Shape`s. A contact begin also carries the contact normal, from `a`
  to `b`. The next step replaces the lists; nothing clears them.

```cpp
world.system<const vphysics::StepEvents>("Bumps")
    .kind(flecs::PostUpdate)
    .each([](flecs::iter &it, size_t, const vphysics::StepEvents &events) {
      for (const vphysics::Contact &contact : events.contact_begin) {
        // contact.a / contact.b are entity ids; shape_a / shape_b say which shape touched; normal: a to b.
      }
    });
```

- **What touches a body now:** `touching(entity)` lists the solid contacts that have contact points (with the
  normal from the entity towards the other) and the visitors inside the entity's own sensor shapes, as of the
  last step. It needs no event flags, so it answers "is the player standing on something?" (a contact whose
  normal points down) without tracking begin and end events (`PhysicsTouching.*`).

Box2D reports an event only for shapes that opt in on their `ShapeDef`:

| Event                 | Opt in                                                                              |
| --------------------- | ----------------------------------------------------------------------------------- |
| Contact begin and end | `contact_events` on either shape.                                                   |
| Hit                   | `hit_events` on either shape; the approach speed must exceed the world's threshold. |
| Sensor begin and end  | `sensor` and `sensor_events` on the sensor, `sensor_events` on the visitor.         |

Sensors see other sensors whose `sensor_events` is set, and filters gate every pair (`PhysicsEvents.*`).

## Queries

`queries.h` answers with entities, closest first for casts, and leaves out shapes whose entity is gone:
`ray_cast_all`, `ray_cast_closest`, `shape_cast_all`, `shape_cast_closest`, `overlap_aabb` (broad phase) and
`overlap_shape` (exact). Build the query shape with `circle_shape` or `box_shape`; a zero translation asks
what a shape touches where it stands (is there room to place something here?). Every hit and overlap carries
`sensor`, so a caller can treat triggers as non-solids, and `QueryFilter{.mask = ...}` chooses categories: the
query's own category is every bit, because Box2D tests the filter both ways.

## Snapshots

To rebuild bodies in another world (moving a group of entities between worlds, rollback), use the handle-free
functions in `snapshot.h`, never a copied `Body` or `Joint`. Capture without modifying the source, restore all
destination bodies, then their shapes and velocity/spin, and finally joints with remapped endpoints.
Mass-centre correction and shape creation order match ordinary creation.

## Never

- **Never keep a `Shape`, `Body` or `Joint` handle across ticks** outside `Body` and `Joint` on their entity.
  Call `entity_of(world, shape)` when you need the entity again; a stored handle outlives its object when the
  entity dies.
- **Never destroy a body or joint yourself** (`b2DestroyBody`, `b2DestroyJoint`): delete the entity or remove
  the component, and the hook frees it. `destroy_shape(shape)` removes one shape; that is the one Box2D
  teardown a gameplay system may call.
- **Never step the world, create another Box2D world, or call `b2World_*` mutators.** The module owns the step;
  `Settings` holds the world settings.
- **Never write `Motion` directly.** Box2D does not see the write and the next step overwrites it; use
  `set_pose` and `set_velocity`.
- **Never copy a `Body` or `Joint` onto another entity.** Two owners free one body twice.

## Build

`CMakeLists.txt` fetches Flecs v4.2.0 and Box2D v3.2.0 (SIMD on, single precision, validation off), unless the
consumer names its own targets (`VPHYSICS_FLECS_TARGET`, `VPHYSICS_BOX2D_TARGET`). Box2D and vphysics compile
with `-ffp-contract=off`, so results do not depend on whether the optimizer fuses multiply-adds. A consumer that
builds Box2D itself must use the same flag, and on Emscripten Box2D's own `-msimd128 -msse2` (Box2D maps
WebAssembly onto its SSE2 path). Box2D stays a private link of vphysics: its types never appear in the public
headers. Box2D allows 128 live worlds per process; disposing a world frees its slot
(`PhysicsOwnership.MoreWorldsInSequenceThanBox2DHolds`, `PhysicsOwnership.DisposingTheWorldFreesTheBox2DWorld`).

The data-only `vphysics::Components` module registers the components and their hooks without a Box2D world or
a system (`PhysicsOwnership.ComponentsImportAloneRegistersWithoutTheWorldOrSystems`). It sets an empty
`StepEvents` and default `Settings`, so a reader's term matches in such a world
(`PhysicsOwnership.ComponentsImportAloneLetsAStepEventsReaderRun`). Creating a body or joint, or writing a
pose, without `vphysics::Module` aborts with a message
(`PhysicsOwnershipDeathTest.CreatingABodyWithoutTheModuleAborts`).
