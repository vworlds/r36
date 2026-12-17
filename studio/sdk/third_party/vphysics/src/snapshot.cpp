#include "vphysics/snapshot.h"

#include "box2d_bridge.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <variant>
#include <vector>

namespace vphysics {
namespace detail {
struct ChainState {
  std::vector<b2Vec2> points;
  std::vector<b2SurfaceMaterial> materials;
};
struct ShapeState {
  b2ShapeDef definition;
  std::variant<b2Circle, b2Polygon, b2Capsule, ChainState> geometry;
};
struct BodyState {
  BodyDef definition;
  std::vector<ShapeState> shapes;
  b2MotionLocks locks{};
  double sleep_threshold = 0;
  bool sleeping_enabled = true;
  bool awake = true;
  bool enabled = true;
  bool bullet = false;
};
struct JointState {
  DistanceJointDef distance;
  bool filter = false;
};
}  // namespace detail

namespace {
b2ShapeDef capture_shape_def(b2ShapeId shape) {
  b2ShapeDef def = b2DefaultShapeDef();
  def.density = b2Shape_GetDensity(shape);
  def.material = b2Shape_GetSurfaceMaterial(shape);
  def.filter = b2Shape_GetFilter(shape);
  def.isSensor = b2Shape_IsSensor(shape);
  def.enableSensorEvents = b2Shape_AreSensorEventsEnabled(shape);
  def.enableContactEvents = b2Shape_AreContactEventsEnabled(shape);
  def.enableHitEvents = b2Shape_AreHitEventsEnabled(shape);
  def.enablePreSolveEvents = b2Shape_ArePreSolveEventsEnabled(shape);
  return def;
}

detail::ChainState capture_chain(b2ChainId chain) {
  std::vector<b2ShapeId> segments(static_cast<size_t>(b2Chain_GetSegmentCount(chain)));
  b2Chain_GetSegments(chain, segments.data(), static_cast<int>(segments.size()));
  if (segments.empty())
    throw std::runtime_error("cannot snapshot empty chain");
  detail::ChainState result;
  for (const auto segment : segments) {
    result.points.push_back(b2Shape_GetChainSegment(segment).segment.point1);
    result.materials.push_back(b2Shape_GetSurfaceMaterial(segment));
  }
  return result;
}
}  // namespace

BodySnapshot capture_body(flecs::entity entity) {
  const b2BodyId body = bridge::body_id(entity);
  if (B2_IS_NULL(body))
    throw std::invalid_argument("snapshot requires a live body");
  auto state = std::make_shared<detail::BodyState>();
  auto &def = state->definition;
  switch (b2Body_GetType(body)) {
    case b2_dynamicBody:
      def.type = BodyType::DYNAMIC;
      break;
    case b2_kinematicBody:
      def.type = BodyType::KINEMATIC;
      break;
    default:
      def.type = BodyType::STATIC;
      break;
  }
  def.position = bridge::from_b2(b2Body_GetPosition(body));
  def.angle = b2Rot_GetAngle(b2Body_GetRotation(body));
  def.velocity = bridge::from_b2(b2Body_GetLinearVelocity(body));
  def.angular_velocity = b2Body_GetAngularVelocity(body);
  def.linear_damping = b2Body_GetLinearDamping(body);
  def.angular_damping = b2Body_GetAngularDamping(body);
  def.gravity_scale = b2Body_GetGravityScale(body);
  state->locks = b2Body_GetMotionLocks(body);
  state->sleep_threshold = b2Body_GetSleepThreshold(body);
  state->sleeping_enabled = b2Body_IsSleepingEnabled(body);
  state->awake = b2Body_IsAwake(body);
  state->enabled = b2Body_IsEnabled(body);
  state->bullet = b2Body_IsBullet(body);
  std::vector<b2ShapeId> shapes(static_cast<size_t>(b2Body_GetShapeCount(body)));
  b2Body_GetShapes(body, shapes.data(), static_cast<int>(shapes.size()));
  // Box2D prepends shape links. Recreate in original creation order.
  std::reverse(shapes.begin(), shapes.end());
  std::vector<uint64_t> chains;
  for (const auto shape : shapes) {
    detail::ShapeState captured{capture_shape_def(shape), b2Circle{}};
    switch (b2Shape_GetType(shape)) {
      case b2_circleShape:
        captured.geometry = b2Shape_GetCircle(shape);
        break;
      case b2_polygonShape:
        captured.geometry = b2Shape_GetPolygon(shape);
        break;
      case b2_capsuleShape:
        captured.geometry = b2Shape_GetCapsule(shape);
        break;
      case b2_chainSegmentShape: {
        const auto chain = b2Shape_GetParentChain(shape);
        const auto key = b2StoreChainId(chain);
        if (std::find(chains.begin(), chains.end(), key) != chains.end())
          continue;
        chains.push_back(key);
        captured.geometry = capture_chain(chain);
        break;
      }
      default:
        throw std::runtime_error("unsupported physics shape in transfer");
    }
    state->shapes.push_back(std::move(captured));
  }
  return {std::move(state)};
}

JointSnapshot capture_joint(flecs::entity entity) {
  const auto *joint = entity.try_get<Joint>();
  if (joint == nullptr || !b2Joint_IsValid(b2LoadJointId(joint->id)))
    throw std::invalid_argument("snapshot requires a live joint");
  const auto id = b2LoadJointId(joint->id);
  auto state = std::make_shared<detail::JointState>();
  if (b2Joint_GetType(id) == b2_filterJoint) {
    state->filter = true;
  } else if (b2Joint_GetType(id) == b2_distanceJoint) {
    auto &def = state->distance;
    def.anchor_a = bridge::from_b2(b2Joint_GetLocalFrameA(id).p);
    def.anchor_b = bridge::from_b2(b2Joint_GetLocalFrameB(id).p);
    def.length = b2DistanceJoint_GetRestLength(id);
    def.spring = b2DistanceJoint_IsSpringEnabled(id);
    def.hertz = b2DistanceJoint_GetSpringHertz(id);
    def.damping_ratio = b2DistanceJoint_GetSpringDampingRatio(id);
    def.collide_connected = b2Joint_GetCollideConnected(id);
    if (b2DistanceJoint_IsLimitEnabled(id) || b2DistanceJoint_IsMotorEnabled(id))
      throw std::runtime_error("transfer supports the physics layer's distance joint contract only");
  } else {
    throw std::runtime_error("unsupported physics joint in transfer");
  }
  return {std::move(state)};
}

void restore_body(flecs::entity entity, const BodySnapshot &snapshot, Vec2 translation) {
  auto def = snapshot.state->definition;
  def.position.x += translation.x;
  def.position.y += translation.y;
  if (!std::isfinite(bridge::to_float(def.position.x)) || !std::isfinite(bridge::to_float(def.position.y)))
    throw std::invalid_argument("transfer placement exceeds physics coordinate range");
  def.velocity = {};
  def.angular_velocity = 0;
  create_body(entity, def);
}

void restore_shapes(flecs::entity entity, const BodySnapshot &snapshot) {
  const auto body = bridge::body_id(entity);
  for (const auto &shape : snapshot.state->shapes) {
    if (const auto *circle = std::get_if<b2Circle>(&shape.geometry)) {
      b2CreateCircleShape(body, &shape.definition, circle);
    } else if (const auto *polygon = std::get_if<b2Polygon>(&shape.geometry)) {
      b2CreatePolygonShape(body, &shape.definition, polygon);
    } else if (const auto *capsule = std::get_if<b2Capsule>(&shape.geometry)) {
      b2CreateCapsuleShape(body, &shape.definition, capsule);
    } else {
      const auto &chain = std::get<detail::ChainState>(shape.geometry);
      auto def = b2DefaultChainDef();
      def.points = chain.points.data();
      def.pointCount = static_cast<int>(chain.points.size());
      def.isLoop = true;
      def.materials = chain.materials.data();
      def.materialCount = static_cast<int>(chain.materials.size());
      def.filter = shape.definition.filter;
      def.enableSensorEvents = shape.definition.enableSensorEvents;
      b2CreateChain(body, &def);
    }
    bridge::correct_mass_center(entity);
  }
}

void restore_velocity(flecs::entity entity, const BodySnapshot &snapshot) {
  const auto &state = *snapshot.state;
  set_velocity(entity, state.definition.velocity, state.definition.angular_velocity);
  const auto body = bridge::body_id(entity);
  b2Body_SetMotionLocks(body, state.locks);
  b2Body_SetSleepThreshold(body, bridge::to_float(state.sleep_threshold));
  b2Body_EnableSleeping(body, state.sleeping_enabled);
  b2Body_SetBullet(body, state.bullet);
  b2Body_SetAwake(body, state.awake);
  if (!state.enabled)
    b2Body_Disable(body);
}

void restore_joint(flecs::entity entity, flecs::entity a, flecs::entity b, const JointSnapshot &snapshot) {
  const bool created = snapshot.state->filter ? create_filter_joint(entity, a, b)
                                              : create_distance_joint(entity, a, b, snapshot.state->distance);
  if (!created)
    throw std::runtime_error("transfer joint endpoints need bodies");
}

ScratchMark snapshot_scratch(flecs::world &world) {
  if (world.id_if_registered<PhysicsWorld>() == 0)
    return {};
  const auto *physics = world.try_get<PhysicsWorld>();
  return physics != nullptr ? ScratchMark{physics->pending.size(), physics->written.size()} : ScratchMark{};
}

void discard_snapshot_scratch(flecs::world &world, ScratchMark mark) {
  if (world.id_if_registered<PhysicsWorld>() == 0 || world.try_get<PhysicsWorld>() == nullptr)
    return;
  auto &physics = world.get_mut<PhysicsWorld>();
  physics.pending.resize(mark.pending);
  physics.written.resize(mark.written);
}

}  // namespace vphysics
