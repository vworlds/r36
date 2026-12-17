#pragma once

#include "vphysics/vec2.h"
#include "vphysics/categories.h"
#include "vphysics/components.h"

#include <flecs.h>

#include <cstdint>
#include <span>
#include <vector>

// Giving entities Box2D bodies, shapes and joints, and moving them from gameplay. Every value
// crosses into Box2D here: a double narrowed to Box2D's float rounds to nearest.
namespace vphysics {

/// How Box2D moves a body.
enum class BodyType {
  STATIC,     // never moves (walls, terrain)
  KINEMATIC,  // moves at its set velocity, unaffected by forces and contacts
  DYNAMIC,    // simulated (players, crates, balls, bullets)
};

/// A new body.
struct BodyDef {
  BodyType type = BodyType::STATIC;
  Vec2 position;                  // metres
  double angle = 0.0;             // radians, counter-clockwise from +x
  Vec2 velocity;                  // metres/second
  double angular_velocity = 0.0;  // radians/second
  double linear_damping = 0.0;    // 1/second
  double angular_damping = 0.0;   // 1/second
  double gravity_scale = 1.0;     // multiplies Settings::gravity for this body
  bool fixed_rotation = false;    // never turns (characters)
  bool bullet = false;            // continuous collision against dynamic bodies too (fast, small things)
};

/// Which shapes a shape touches: two shapes touch when each one's category is in the other's mask.
struct Filter {
  uint64_t category = 1;
  uint64_t mask = CAT_ALL;
};

/// A new shape's filter, material and events.
struct ShapeDef {
  Filter filter;
  double density = 1.0;      // kg/m^2
  double friction = 0.6;     // coefficient
  double restitution = 0.0;  // ratio
  /// A sensor detects overlaps and never collides.
  bool sensor = false;
  /// On a sensor: report overlaps. On a solid: let sensors see it.
  bool sensor_events = false;
  /// Report contact begin and end with this shape.
  bool contact_events = false;
  /// Report hits faster than the world's threshold with this shape.
  bool hit_events = false;
};

/// A distance joint: a rod or spring between two anchors.
struct DistanceJointDef {
  Vec2 anchor_a;               // metres, in a's body frame
  Vec2 anchor_b;               // metres, in b's body frame
  double length = 1.0;         // metres, rest length anchor to anchor
  bool spring = false;         // false: a rigid rod
  double hertz = 0.0;          // spring stiffness, cycles/second
  double damping_ratio = 0.0;  // spring damping, dimensionless
  bool collide_connected = false;
};

/// Something touching one of an entity's shapes now (see touching).
struct Touch {
  flecs::entity_t other = 0;  // the other shape's entity
  Shape shape;                // the entity's own shape
  Shape other_shape;
  Vec2 normal;                // solid contacts: unit, from the entity towards `other`; sensor overlaps: zero
  bool sensor = false;        // a visitor inside one of the entity's sensor shapes, not a solid contact
};

/// Live Box2D object counts of a world.
struct Stats {
  int bodies = 0;
  int shapes = 0;  // a chain counts each segment
  int joints = 0;
  int contacts = 0;
};

/// Creates `entity`'s Box2D body and sets Body and Motion on it. Creating it again replaces the
/// previous body. Inside a system the components arrive at the merge, yet the body is usable at
/// once by every function here; if the entity dies first, the next frame destroys the body.
void create_body(flecs::entity entity, const BodyDef &def);

/// Adds a circle of `radius` metres centred at `center` (body frame) to the entity's body.
/// Returns a null Shape when the entity has no body.
Shape add_circle(flecs::entity entity, const ShapeDef &def, double radius, Vec2 center = {});

/// Adds a box of half-extents `half_width` x `half_height` metres centred at `center` and rotated
/// by `angle` radians (body frame).
Shape add_box(flecs::entity entity, const ShapeDef &def, double half_width, double half_height, Vec2 center = {},
              double angle = 0.0);

/// Adds a capsule: the segment from `center1` to `center2` (body frame) rounded by `radius` metres. A
/// character standing on a capsule slides over the seams between boxes and tiles without catching.
Shape add_capsule(flecs::entity entity, const ShapeDef &def, Vec2 center1, Vec2 center2, double radius);

/// Adds the convex hull of `points` (body frame, 3 to 8 points). Returns a null Shape when the
/// points have no valid hull or the entity has no body.
Shape add_polygon(flecs::entity entity, const ShapeDef &def, std::span<const Vec2> points);

/// Adds a closed, one-sided chain through `points` (body frame, at least 4 points).
/// The last point connects to the first; do not repeat the first point or supply ghost vertices.
/// Solids touch it from the side its winding faces outward: counter-clockwise points keep things
/// out. Its segments report the body's entity. Chains carry no contact or hit events and density;
/// `def.contact_events`, `def.hit_events` and `def.density` are ignored.
bool add_chain(flecs::entity entity, const ShapeDef &def, std::span<const Vec2> points);

/// Removes one shape from its body.
void destroy_shape(Shape shape);

/// Creates a distance joint between the bodies of `a` and `b` and makes `joint` its owner: Joint,
/// (JointBodyA, a) and (JointBodyB, b), so deleting either body deletes `joint`. Returns false
/// when either entity has no body.
bool create_distance_joint(flecs::entity joint, flecs::entity a, flecs::entity b, const DistanceJointDef &def);

/// Creates a filter joint, which stops the bodies of `a` and `b` colliding, owned by `joint` as
/// in create_distance_joint.
bool create_filter_joint(flecs::entity joint, flecs::entity a, flecs::entity b);

/// Teleports the body (spawn placement, wrap-around) and updates Motion; it is listed in the next
/// StepEvents::moved. Returns false when `entity` has no body.
bool set_pose(flecs::entity entity, Vec2 position, double angle);

/// Moves the body to `position` keeping its exact Box2D rotation (wraps, pushes and group
/// translations: writers that change only the position), updates Motion and lists it in the next
/// StepEvents::moved. Returns false when `entity` has no body.
bool set_position(flecs::entity entity, Vec2 position);

/// Sets the body's velocity and updates Motion; it is listed in the next StepEvents::moved.
/// Returns false when `entity` has no body.
bool set_velocity(flecs::entity entity, Vec2 velocity, double angular_velocity);

/// Changes the body's damping (1/second).
bool set_damping(flecs::entity entity, double linear, double angular);

/// Changes how Box2D moves the body (freezing something in place as STATIC, releasing it as DYNAMIC).
bool set_body_type(flecs::entity entity, BodyType type);

/// Applies a force (newtons) at the centre of mass for the next step. Box2D clears forces after
/// each step: apply it every tick from OnUpdate. Exactly zero is a no-op and never wakes a body.
bool apply_force(flecs::entity entity, Vec2 force);

/// Applies a torque (newton metres, counter-clockwise) for the next step, like apply_force.
/// Exactly zero is a no-op and never wakes a body.
bool apply_torque(flecs::entity entity, double torque);

/// Changes the velocity at once by `impulse` (kg m/s) at the centre of mass.
/// Exactly zero is a no-op and never wakes a body.
bool apply_impulse(flecs::entity entity, Vec2 impulse);

/// Changes the angular velocity at once by `impulse` (kg m^2/s).
/// Exactly zero is a no-op and never wakes a body.
bool apply_angular_impulse(flecs::entity entity, double impulse);

/// What touches the entity's body as of the last step: the solid contacts that have contact points, and the
/// shapes inside the entity's own sensor shapes. The other side of a sensor overlap is listed by the sensor's
/// entity, not by the visitor's. Empty without a body. Contacts need no event flags.
std::vector<Touch> touching(flecs::entity entity);

/// Whether `entity` has a live body.
bool has_body(flecs::entity entity);

/// The body's mass (kg), 0 without a body or for a static body.
double mass(flecs::entity entity);

/// The body's rotational inertia about its centre of mass (kg m^2), 0 without a body.
double rotational_inertia(flecs::entity entity);

/// Whether the body is awake: a sleeping body does not move and is not published.
bool is_awake(flecs::entity entity);

/// Whether `shape` is a sensor.
bool is_sensor(Shape shape);

/// Rotation-independent radius covering all nonsensor shapes about the body origin, metres.
/// Returns zero without solid shapes. Reads geometry without retaining physics handles.
double solid_extent(flecs::entity entity);

/// The body's centre of mass in its own frame, `(0, 0)` without a body. Shapes symmetric about the
/// origin give exactly `(0, 0)` (see the mass-centre correction in docs/physics.md).
Vec2 mass_center(flecs::entity entity);

/// The live entity owning the body of `shape`, or a null entity when the shape or body is gone.
flecs::entity entity_of(const flecs::world &world, Shape shape);

/// The world's live Box2D object counts.
Stats stats(const flecs::world &world);

}  // namespace vphysics
