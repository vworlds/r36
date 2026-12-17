#pragma once

#include "vphysics/vec2.h"

#include <flecs.h>

#include <cstdint>
#include <vector>

// The physics data of a Flecs world, registered by the data-only vphysics::Components module.
// One Box2D world per Flecs world, created by importing vphysics::Module (module.h). Game logic
// computes in double precision and Box2D in float: this library is the boundary, so nothing here
// is a Box2D type. Box2D handles are opaque integers that live only in Body and Joint, whose
// on_remove hooks free them.
namespace vphysics {

/// Solver sub-steps per tick, unless Settings says otherwise.
inline constexpr int SUB_STEPS = 4;

/// Singleton: how the world steps. Components sets the defaults (no gravity, SUB_STEPS); change it at any time:
/// `world.set(vphysics::Settings{.gravity = {0.0, -9.8}})`. The step reads it every tick.
struct Settings {
  Vec2 gravity;                 // metres/second^2
  int sub_steps = SUB_STEPS;    // solver sub-steps per tick
};

/// One shape of a body, as events and queries report it. Compare it with the value an add_*
/// function returned to tell a body's shapes apart (a hull from a pickup sensor). The
/// handle is valid while its body lives; never keep it across ticks.
struct Shape {
  uint64_t id = 0;  // opaque Box2D shape id

  friend bool operator==(const Shape &, const Shape &) = default;
};

/// A body or joint handed to Box2D in this frame, checked against its entity in a later frame.
struct PendingHandle {
  flecs::entity_t entity = 0;
  uint64_t body = 0;   // opaque Box2D body id, or 0
  uint64_t joint = 0;  // opaque Box2D joint id, or 0
  int64_t frame = 0;   // frame_count_total when the handle was created
};

/// Singleton: the world's Box2D world. Its on_remove hook destroys the Box2D world and with it
/// every body, shape and joint, so disposing the Flecs world frees all of physics. Importing
/// vphysics::Components registers it but creates nothing: importing vphysics::Module creates the
/// world. Creating a body or joint, or writing a pose, without it aborts with a message.
struct PhysicsWorld {
  uint32_t id = 0;  // opaque Box2D world id
  /// Handles whose owning component may still be queued; see SettlePhysicsHandles in module.cpp.
  std::vector<PendingHandle> pending;
  /// Entities written by set_pose or set_velocity since the last publication; the next one lists
  /// them in StepEvents::moved.
  std::vector<flecs::entity_t> written;
  /// Bodies whose Body was removed, not yet destroyed. Box2D recycles body and shape ids and
  /// sensor slots in destruction order, and a merge removes components in table order, so they
  /// are destroyed in body-index order before the next world access (a body creation, a world
  /// query or the step). Storage order then never reaches the simulation.
  std::vector<uint64_t> removed;
};

/// The entity's Box2D body, set by create_body. The body owns its shapes. The on_remove hook
/// hands the body to PhysicsWorld::removed when the component or entity goes (or destroys it at
/// world teardown). Never copy it to another entity.
struct Body {
  uint64_t id = 0;     // opaque Box2D body id
  uint32_t world = 0;  // opaque Box2D world id
};

/// A joint entity's Box2D joint, set by create_distance_joint or create_filter_joint. The joint
/// entity holds (JointBodyA, a) and (JointBodyB, b), so it dies with either body.
struct Joint {
  uint64_t id = 0;     // opaque Box2D joint id
  uint32_t world = 0;  // opaque Box2D world id
};

/// Relationship from a joint entity to its first body; deleting the body deletes the joint entity.
struct JointBodyA {};
/// Relationship from a joint entity to its second body; deleting the body deletes the joint entity.
struct JointBodyB {};

/// The body's pose and velocity, set by create_body, written by each step for the bodies Box2D
/// moved (listed in StepEvents::moved) and by set_pose and set_velocity. Read it; never write it.
/// Values are Box2D's floats widened to double, so they are exactly what Box2D holds.
struct Motion {
  Vec2 position;                  // metres
  double angle = 0.0;             // radians, counter-clockwise from +x
  Vec2 velocity;                  // metres/second
  double angular_velocity = 0.0;  // radians/second, counter-clockwise
};

/// Two shapes that began or stopped touching. Either entity may be 0 when an end event follows a
/// destruction.
struct Contact {
  flecs::entity_t a = 0;
  flecs::entity_t b = 0;
  Shape shape_a;
  Shape shape_b;
  Vec2 normal;  // begin events: unit, from a to b, when they began touching; end events: zero
};

/// Two shapes that hit faster than the world's hit-event threshold.
struct Hit {
  flecs::entity_t a = 0;
  flecs::entity_t b = 0;
  Shape shape_a;
  Shape shape_b;
  Vec2 point;          // metres, world
  Vec2 normal;         // unit, from a to b
  double speed = 0.0;  // metres/second, approach speed
};

/// A visitor shape that began or stopped overlapping a sensor shape.
struct SensorOverlap {
  flecs::entity_t sensor = 0;
  flecs::entity_t visitor = 0;
  Shape sensor_shape;
  Shape visitor_shape;
};

/// Singleton scratch: what this tick's step produced, published in OnValidate after the step and
/// replaced by the next tick's step. Gameplay reads it from PostUpdate on; nothing clears it.
/// vphysics::Components sets it empty, so a reader matches even without the full module.
/// Entities are ids resolved at publication: check is_alive before use.
struct StepEvents {
  std::vector<Contact> contact_begin;
  std::vector<Contact> contact_end;
  std::vector<Hit> hits;
  std::vector<SensorOverlap> sensor_begin;
  std::vector<SensorOverlap> sensor_end;
  /// Bodies whose Motion changed: those written by set_pose or set_velocity since the last
  /// publication, then those Box2D moved in this step. A body can appear more than once. Feeding
  /// replication walks this list, never every body.
  std::vector<flecs::entity_t> moved;
};

/// Registers physics' components and an empty StepEvents, without creating a Box2D world or a
/// system. Import it from a module (or test) that only reads physics data: Motion, StepEvents.
/// Importing vphysics::Module imports it and additionally creates the world's Box2D world and the
/// step systems.
struct Components {
  explicit Components(flecs::world &world);
};

}  // namespace vphysics
