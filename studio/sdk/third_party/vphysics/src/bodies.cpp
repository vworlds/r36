#include "vphysics/bodies.h"

#include "box2d_bridge.h"
#include "vphysics/components.h"

#include <box2d/box2d.h>
#include <flecs.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <ranges>
#include <span>
#include <vector>

namespace vphysics {

namespace {

using bridge::body_id;
using bridge::from_b2;
using bridge::shape_of;
using bridge::to_b2;
using bridge::to_float;

// Box2D user data is a pointer, 32 bits on wasm: it carries the entity's index, and the owner is
// confirmed against Body or the pending list before use.
void *user_data_of(flecs::entity entity) {
  const auto index = static_cast<uint32_t>(entity.id());
  return reinterpret_cast<void *>(static_cast<uintptr_t>(index));  // NOLINT(performance-no-int-to-ptr)
}

// The full module's Box2D world. A world that imported only vphysics::Components has none: say so
// and abort rather than fail inside Flecs or Box2D.
PhysicsWorld &physics_world(const flecs::world &world) {
  auto *physics = world.try_get_mut<PhysicsWorld>();
  if (physics == nullptr) {
    std::fputs("physics: no Box2D world; import vphysics::Module, not only vphysics::Components\n", stderr);
    std::abort();
  }
  return *physics;
}

int64_t frame_of(const flecs::world &world) { return static_cast<int64_t>(world.get_info()->frame_count_total); }

b2BodyType to_b2(BodyType type) {
  switch (type) {
    case BodyType::KINEMATIC:
      return b2_kinematicBody;
    case BodyType::DYNAMIC:
      return b2_dynamicBody;
    case BodyType::STATIC:
      break;
  }
  return b2_staticBody;
}

b2ShapeDef shape_def(const ShapeDef &def) {
  b2ShapeDef shape = b2DefaultShapeDef();
  shape.filter.categoryBits = def.filter.category;
  shape.filter.maskBits = def.filter.mask;
  shape.density = to_float(def.density);
  shape.material.friction = to_float(def.friction);
  shape.material.restitution = to_float(def.restitution);
  shape.isSensor = def.sensor;
  shape.enableSensorEvents = def.sensor_events;
  shape.enableContactEvents = def.contact_events;
  shape.enableHitEvents = def.hit_events;
  return shape;
}

Motion motion_of(b2BodyId body) {
  return Motion{.position = from_b2(b2Body_GetPosition(body)),
                .angle = static_cast<double>(b2Rot_GetAngle(b2Body_GetRotation(body))),
                .velocity = from_b2(b2Body_GetLinearVelocity(body)),
                .angular_velocity = static_cast<double>(b2Body_GetAngularVelocity(body))};
}

// Single-precision polygon integration can leave a symmetric body's mass centre nanometres
// off-origin, causing drift/spin under symmetric constraints. Snap only numerical-scale offsets;
// preserve mass, inertia and genuine offsets.
void correct_mass_center(b2BodyId body) {
  b2MassData mass = b2Body_GetMassData(body);
  const double x = mass.center.x;
  const double y = mass.center.y;
  if (mass.mass <= 0 || (x == 0 && y == 0))
    return;
  const b2AABB bounds = b2Body_ComputeBounds(body);
  const double extent = std::max(static_cast<double>(bounds.upperBound.x) - bounds.lowerBound.x,
                                 static_cast<double>(bounds.upperBound.y) - bounds.lowerBound.y) *
                        0.5;
  constexpr double center_noise_relative = 8.0 / 8388608.0;  // 8 × 2^-23
  const double tolerance = center_noise_relative * extent;
  if (x * x + y * y <= tolerance * tolerance) {
    mass.center = b2Vec2_zero;
    b2Body_SetMassData(body, mass);
  }
}

// Writes the mirror in place when the entity has it (immediate), else through the command queue.
void write_motion(flecs::entity entity, b2BodyId body) {
  const Motion motion = motion_of(body);
  if (auto *current = entity.try_get_mut<Motion>()) {
    *current = motion;
  } else {
    entity.set(motion);
  }
  physics_world(entity.world()).written.push_back(entity.id());
}

bool own_joint(flecs::entity joint, flecs::entity a, flecs::entity b, b2JointId id) {
  const flecs::world world = joint.world();
  auto &physics = physics_world(world);
  const uint64_t stored = b2StoreJointId(id);
  joint.add<JointBodyA>(a).add<JointBodyB>(b).set(Joint{.id = stored, .world = physics.id});
  physics.pending.push_back({.entity = joint.id(), .body = 0, .joint = stored, .frame = frame_of(world)});
  return true;
}

bool joint_bodies(flecs::entity joint, flecs::entity a, flecs::entity b, b2JointDef &base) {
  base.bodyIdA = body_id(a);
  base.bodyIdB = body_id(b);
  base.userData = user_data_of(joint);
  return B2_IS_NON_NULL(base.bodyIdA) && B2_IS_NON_NULL(base.bodyIdB);
}

bool owns(flecs::entity entity, b2BodyId body) {
  const Body *owned = entity.try_get<Body>();
  return owned != nullptr && owned->id == b2StoreBodyId(body);
}

}  // namespace

void bridge::correct_mass_center(flecs::entity entity) { vphysics::correct_mass_center(body_id(entity)); }

void create_body(flecs::entity entity, const BodyDef &def) {
  const flecs::world world = entity.world();
  auto &physics = physics_world(world);
  // Recycled ids must not depend on the order of earlier removals.
  bridge::destroy_removed_bodies(physics);
  // Setting Body over an existing one runs no hook: free the body it replaces.
  const b2BodyId previous = body_id(entity);
  if (B2_IS_NON_NULL(previous)) {
    b2DestroyBody(previous);
  }
  b2BodyDef body = b2DefaultBodyDef();
  body.type = to_b2(def.type);
  body.position = to_b2(def.position);
  body.rotation = b2MakeRot(to_float(def.angle));
  body.linearVelocity = to_b2(def.velocity);
  body.angularVelocity = to_float(def.angular_velocity);
  body.linearDamping = to_float(def.linear_damping);
  body.angularDamping = to_float(def.angular_damping);
  body.gravityScale = to_float(def.gravity_scale);
  body.motionLocks.angularZ = def.fixed_rotation;
  body.isBullet = def.bullet;
  body.userData = user_data_of(entity);
  const b2BodyId id = b2CreateBody(b2LoadWorldId(physics.id), &body);
  const uint64_t stored = b2StoreBodyId(id);
  entity.set(Body{.id = stored, .world = physics.id}).set(motion_of(id));
  physics.pending.push_back({.entity = entity.id(), .body = stored, .joint = 0, .frame = frame_of(world)});
}

Shape add_circle(flecs::entity entity, const ShapeDef &def, double radius, Vec2 center) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return {};
  }
  const b2ShapeDef shape = shape_def(def);
  const b2Circle circle{.center = to_b2(center), .radius = to_float(radius)};
  const Shape result = shape_of(b2CreateCircleShape(body, &shape, &circle));
  correct_mass_center(body);
  return result;
}

Shape add_box(flecs::entity entity, const ShapeDef &def, double half_width, double half_height, Vec2 center,
              double angle) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return {};
  }
  const b2ShapeDef shape = shape_def(def);
  const b2Polygon box =
      b2MakeOffsetBox(to_float(half_width), to_float(half_height), to_b2(center), b2MakeRot(to_float(angle)));
  const Shape result = shape_of(b2CreatePolygonShape(body, &shape, &box));
  correct_mass_center(body);
  return result;
}

Shape add_capsule(flecs::entity entity, const ShapeDef &def, Vec2 center1, Vec2 center2, double radius) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return {};
  }
  const b2ShapeDef shape = shape_def(def);
  const b2Capsule capsule{.center1 = to_b2(center1), .center2 = to_b2(center2), .radius = to_float(radius)};
  const Shape result = shape_of(b2CreateCapsuleShape(body, &shape, &capsule));
  correct_mass_center(body);
  return result;
}

Shape add_polygon(flecs::entity entity, const ShapeDef &def, std::span<const Vec2> points) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body) || points.size() < 3 || points.size() > B2_MAX_POLYGON_VERTICES) {
    return {};
  }
  std::vector<b2Vec2> vertices;
  vertices.reserve(points.size());
  std::ranges::transform(points, std::back_inserter(vertices), [](Vec2 point) { return to_b2(point); });
  const b2Hull hull = b2ComputeHull(vertices.data(), static_cast<int>(vertices.size()));
  if (hull.count == 0) {
    return {};
  }
  const b2ShapeDef shape = shape_def(def);
  const b2Polygon polygon = b2MakePolygon(&hull, 0.0F);
  const Shape result = shape_of(b2CreatePolygonShape(body, &shape, &polygon));
  correct_mass_center(body);
  return result;
}

bool add_chain(flecs::entity entity, const ShapeDef &def, std::span<const Vec2> points) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body) || points.size() < 4) {
    return false;
  }
  std::vector<b2Vec2> vertices;
  vertices.reserve(points.size());
  std::ranges::transform(points, std::back_inserter(vertices), [](Vec2 point) { return to_b2(point); });
  b2SurfaceMaterial material = b2DefaultSurfaceMaterial();
  material.friction = to_float(def.friction);
  material.restitution = to_float(def.restitution);
  b2ChainDef chain = b2DefaultChainDef();
  chain.points = vertices.data();
  chain.pointCount = static_cast<int>(vertices.size());
  chain.materials = &material;
  chain.materialCount = 1;
  chain.filter.categoryBits = def.filter.category;
  chain.filter.maskBits = def.filter.mask;
  chain.isLoop = true;
  chain.enableSensorEvents = def.sensor_events;
  return B2_IS_NON_NULL(b2CreateChain(body, &chain));
}

void destroy_shape(Shape shape) {
  const b2ShapeId id = bridge::shape_id(shape);
  if (b2Shape_IsValid(id)) {
    const b2BodyId body = b2Shape_GetBody(id);
    b2DestroyShape(id, true);
    correct_mass_center(body);
  }
}

bool create_distance_joint(flecs::entity joint, flecs::entity a, flecs::entity b, const DistanceJointDef &def) {
  b2DistanceJointDef distance = b2DefaultDistanceJointDef();
  if (!joint_bodies(joint, a, b, distance.base)) {
    return false;
  }
  distance.base.localFrameA.p = to_b2(def.anchor_a);
  distance.base.localFrameB.p = to_b2(def.anchor_b);
  distance.base.collideConnected = def.collide_connected;
  distance.length = to_float(def.length);
  distance.enableSpring = def.spring;
  distance.hertz = to_float(def.hertz);
  distance.dampingRatio = to_float(def.damping_ratio);
  return own_joint(joint, a, b, b2CreateDistanceJoint(b2Body_GetWorld(distance.base.bodyIdA), &distance));
}

bool create_filter_joint(flecs::entity joint, flecs::entity a, flecs::entity b) {
  b2FilterJointDef filter = b2DefaultFilterJointDef();
  if (!joint_bodies(joint, a, b, filter.base)) {
    return false;
  }
  return own_joint(joint, a, b, b2CreateFilterJoint(b2Body_GetWorld(filter.base.bodyIdA), &filter));
}

bool set_pose(flecs::entity entity, Vec2 position, double angle) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  b2Body_SetTransform(body, to_b2(position), b2MakeRot(to_float(angle)));
  write_motion(entity, body);
  return true;
}

bool set_position(flecs::entity entity, Vec2 position) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  // The body's own b2Rot, not b2MakeRot of Motion's widened angle: b2MakeRot's approximation does
  // not round-trip, so rebuilding the rotation would turn the body by about 1e-3 rad.
  b2Body_SetTransform(body, to_b2(position), b2Body_GetRotation(body));
  write_motion(entity, body);
  return true;
}

bool set_velocity(flecs::entity entity, Vec2 velocity, double angular_velocity) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  b2Body_SetLinearVelocity(body, to_b2(velocity));
  b2Body_SetAngularVelocity(body, to_float(angular_velocity));
  write_motion(entity, body);
  return true;
}

bool set_damping(flecs::entity entity, double linear, double angular) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  b2Body_SetLinearDamping(body, to_float(linear));
  b2Body_SetAngularDamping(body, to_float(angular));
  return true;
}

bool set_body_type(flecs::entity entity, BodyType type) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  b2Body_SetType(body, to_b2(type));
  // Type changes recompute Box2D mass directly.
  // The symmetric-centre correction belongs to shape edits, not static -> dynamic release.
  return true;
}

bool apply_force(flecs::entity entity, Vec2 force) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  if (force.x == 0 && force.y == 0)
    return true;
  b2Body_ApplyForceToCenter(body, to_b2(force), true);
  return true;
}

bool apply_torque(flecs::entity entity, double torque) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  if (torque == 0)
    return true;
  b2Body_ApplyTorque(body, to_float(torque), true);
  return true;
}

bool apply_impulse(flecs::entity entity, Vec2 impulse) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  if (impulse.x == 0 && impulse.y == 0)
    return true;
  b2Body_ApplyLinearImpulseToCenter(body, to_b2(impulse), true);
  return true;
}

bool apply_angular_impulse(flecs::entity entity, double impulse) {
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return false;
  }
  if (impulse == 0)
    return true;
  b2Body_ApplyAngularImpulse(body, to_float(impulse), true);
  return true;
}

std::vector<Touch> touching(flecs::entity entity) {
  std::vector<Touch> result;
  const b2BodyId body = body_id(entity);
  if (B2_IS_NULL(body)) {
    return result;
  }
  const flecs::world world = entity.world();
  std::vector<b2ContactData> contacts(static_cast<size_t>(b2Body_GetContactCapacity(body)));
  const int count = b2Body_GetContactData(body, contacts.data(), static_cast<int>(contacts.size()));
  for (int i = 0; i < count; ++i) {
    const b2ContactData &contact = contacts[static_cast<size_t>(i)];
    if (contact.manifold.pointCount == 0) {
      continue;  // the bounding boxes overlap, the shapes do not touch
    }
    const bool mine_is_a = B2_ID_EQUALS(b2Shape_GetBody(contact.shapeIdA), body);
    const b2ShapeId mine = mine_is_a ? contact.shapeIdA : contact.shapeIdB;
    const b2ShapeId other = mine_is_a ? contact.shapeIdB : contact.shapeIdA;
    const flecs::entity other_entity = bridge::entity_of(world, other);
    const Vec2 normal = from_b2(contact.manifold.normal);
    result.push_back(Touch{.other = other_entity.id(),
                           .shape = shape_of(mine),
                           .other_shape = shape_of(other),
                           .normal = mine_is_a ? normal : Vec2{-normal.x, -normal.y},
                           .sensor = false});
  }
  std::vector<b2ShapeId> shapes(static_cast<size_t>(b2Body_GetShapeCount(body)));
  b2Body_GetShapes(body, shapes.data(), static_cast<int>(shapes.size()));
  std::vector<b2ShapeId> visitors;
  for (const b2ShapeId shape : shapes) {
    if (!b2Shape_IsSensor(shape)) {
      continue;
    }
    visitors.resize(static_cast<size_t>(b2Shape_GetSensorCapacity(shape)));
    const int inside = b2Shape_GetSensorData(shape, visitors.data(), static_cast<int>(visitors.size()));
    for (int i = 0; i < inside; ++i) {
      const b2ShapeId visitor = visitors[static_cast<size_t>(i)];
      result.push_back(Touch{.other = bridge::entity_of(world, visitor).id(),
                             .shape = shape_of(shape),
                             .other_shape = shape_of(visitor),
                             .normal = {},
                             .sensor = true});
    }
  }
  return result;
}

bool has_body(flecs::entity entity) { return B2_IS_NON_NULL(body_id(entity)); }

double mass(flecs::entity entity) {
  const b2BodyId body = body_id(entity);
  return B2_IS_NULL(body) ? 0.0 : static_cast<double>(b2Body_GetMass(body));
}

double rotational_inertia(flecs::entity entity) {
  const b2BodyId body = body_id(entity);
  return B2_IS_NULL(body) ? 0.0 : static_cast<double>(b2Body_GetRotationalInertia(body));
}

bool is_awake(flecs::entity entity) {
  const b2BodyId body = body_id(entity);
  return B2_IS_NON_NULL(body) && b2Body_IsAwake(body);
}

bool is_sensor(Shape shape) {
  const b2ShapeId id = bridge::shape_id(shape);
  return b2Shape_IsValid(id) && b2Shape_IsSensor(id);
}

flecs::entity entity_of(const flecs::world &world, Shape shape) {
  return bridge::entity_of(world, bridge::shape_id(shape));
}

Stats stats(const flecs::world &world) {
  const b2Counters counters = b2World_GetCounters(bridge::world_id(world));
  return Stats{.bodies = counters.bodyCount,
               .shapes = counters.shapeCount,
               .joints = counters.jointCount,
               .contacts = counters.contactCount};
}

namespace bridge {

b2WorldId world_id(const flecs::world &world) {
  auto &physics = world.get_mut<PhysicsWorld>();
  destroy_removed_bodies(physics);
  return b2LoadWorldId(physics.id);
}

void destroy_removed_bodies(PhysicsWorld &physics) {
  if (physics.removed.empty())
    return;
  std::ranges::sort(physics.removed, {}, [](uint64_t stored) { return b2LoadBodyId(stored).index1; });
  for (const uint64_t stored : physics.removed) {
    const b2BodyId body = b2LoadBodyId(stored);
    if (b2Body_IsValid(body))
      b2DestroyBody(body);
  }
  physics.removed.clear();
}

b2BodyId body_id(flecs::entity entity) {
  if (!entity.is_alive()) {
    return b2_nullBodyId;
  }
  if (const Body *body = entity.try_get<Body>()) {
    const b2BodyId id = b2LoadBodyId(body->id);
    // A recreate inside a system freed the stored body immediately but its component is queued:
    // fall through to the pending list, whose newest handle names the replacement body.
    if (b2World_IsValid(b2LoadWorldId(body->world)) && b2Body_IsValid(id)) {
      return id;
    }
  }
  const PhysicsWorld *physics = entity.world().try_get<PhysicsWorld>();
  if (physics == nullptr) {
    return b2_nullBodyId;
  }
  // The newest pending body of this entity, whose Body is still queued.
  for (const PendingHandle &handle : physics->pending | std::views::reverse) {
    if (handle.entity == entity.id() && handle.body != 0) {
      const b2BodyId id = b2LoadBodyId(handle.body);
      return b2Body_IsValid(id) ? id : b2_nullBodyId;
    }
  }
  return b2_nullBodyId;
}

flecs::entity entity_of(const flecs::world &world, b2BodyId body) {
  if (!b2Body_IsValid(body)) {
    return flecs::entity::null(world);
  }
  const auto index = reinterpret_cast<uintptr_t>(b2Body_GetUserData(body));
  if (index != 0) {
    const flecs::entity entity = world.get_alive(static_cast<flecs::entity_t>(index));
    if (entity && owns(entity, body)) {
      return entity;
    }
  }
  const uint64_t stored = b2StoreBodyId(body);
  for (const PendingHandle &handle : world.get<PhysicsWorld>().pending) {
    if (handle.body == stored && world.is_alive(handle.entity)) {
      return flecs::entity(world, handle.entity);
    }
  }
  return flecs::entity::null(world);
}

flecs::entity entity_of(const flecs::world &world, b2ShapeId shape) {
  if (!b2Shape_IsValid(shape)) {
    return flecs::entity::null(world);
  }
  return entity_of(world, b2Shape_GetBody(shape));
}

}  // namespace bridge

}  // namespace vphysics
