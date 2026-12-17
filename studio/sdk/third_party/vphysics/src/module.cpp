#include "vphysics/module.h"

#include "box2d_bridge.h"
#include "vphysics/components.h"

#include <box2d/box2d.h>
#include <flecs.h>

#include <algorithm>

namespace vphysics {

namespace {

using bridge::entity_of;
using bridge::from_b2;
using bridge::shape_of;

bool owns_body(const flecs::world &world, const PendingHandle &handle) {
  if (!world.is_alive(handle.entity)) {
    return false;
  }
  const Body *body = flecs::entity(world, handle.entity).try_get<Body>();
  return body != nullptr && body->id == handle.body;
}

bool owns_joint(const flecs::world &world, const PendingHandle &handle) {
  if (!world.is_alive(handle.entity)) {
    return false;
  }
  const Joint *joint = flecs::entity(world, handle.entity).try_get<Joint>();
  return joint != nullptr && joint->id == handle.joint;
}

// Handles are created immediately but their component is set through the system's command queue.
// If the entity died before that command merged, the set is dropped and nothing would free the
// Box2D object. Every command of a frame has merged when the next frame starts, so a handle older
// than this frame is settled: kept when its entity holds it, destroyed otherwise.
void settle_handles(const flecs::world &world, PhysicsWorld &physics) {
  bridge::destroy_removed_bodies(physics);
  const auto frame = static_cast<int64_t>(world.get_info()->frame_count_total);
  std::erase_if(physics.pending, [&world, frame](const PendingHandle &handle) {
    if (handle.frame >= frame) {
      return false;
    }
    const b2BodyId body = b2LoadBodyId(handle.body);
    if (handle.body != 0 && !owns_body(world, handle) && b2Body_IsValid(body)) {
      b2DestroyBody(body);
    }
    const b2JointId joint = b2LoadJointId(handle.joint);
    if (handle.joint != 0 && !owns_joint(world, handle) && b2Joint_IsValid(joint)) {
      b2DestroyJoint(joint);
    }
    return true;
  });
}

void publish_moves(const flecs::world &world, const PhysicsWorld &physics, StepEvents &events) {
  events.moved.assign(physics.written.begin(), physics.written.end());
  const b2BodyEvents moves = b2World_GetBodyEvents(b2LoadWorldId(physics.id));
  for (int i = 0; i < moves.moveCount; ++i) {
    const b2BodyMoveEvent &move = moves.moveEvents[i];
    const flecs::entity entity = entity_of(world, move.bodyId);
    if (!entity) {
      continue;
    }
    events.moved.push_back(entity.id());
    // In place: Motion is set with the body, so this write is not structural. A body whose Motion
    // is still queued (created this frame in a system) gets it from create_body at the merge.
    if (auto *motion = entity.try_get_mut<Motion>()) {
      motion->position = from_b2(move.transform.p);
      motion->angle = static_cast<double>(b2Rot_GetAngle(move.transform.q));
      motion->velocity = from_b2(b2Body_GetLinearVelocity(move.bodyId));
      motion->angular_velocity = static_cast<double>(b2Body_GetAngularVelocity(move.bodyId));
    }
  }
}

Contact contact_of(const flecs::world &world, b2ShapeId a, b2ShapeId b) {
  return Contact{.a = entity_of(world, a).id(),
                 .b = entity_of(world, b).id(),
                 .shape_a = shape_of(a),
                 .shape_b = shape_of(b),
                 .normal = {}};
}

SensorOverlap overlap_of(const flecs::world &world, b2ShapeId sensor, b2ShapeId visitor) {
  return SensorOverlap{.sensor = entity_of(world, sensor).id(),
                       .visitor = entity_of(world, visitor).id(),
                       .sensor_shape = shape_of(sensor),
                       .visitor_shape = shape_of(visitor)};
}

void publish_contacts(const flecs::world &world, const PhysicsWorld &physics, StepEvents &events) {
  const b2ContactEvents contacts = b2World_GetContactEvents(b2LoadWorldId(physics.id));
  events.contact_begin.clear();
  for (int i = 0; i < contacts.beginCount; ++i) {
    const b2ContactBeginTouchEvent &event = contacts.beginEvents[i];
    Contact contact = contact_of(world, event.shapeIdA, event.shapeIdB);
    if (b2Contact_IsValid(event.contactId)) {
      contact.normal = from_b2(b2Contact_GetData(event.contactId).manifold.normal);
    }
    events.contact_begin.push_back(contact);
  }
  events.contact_end.clear();
  for (int i = 0; i < contacts.endCount; ++i) {
    const b2ContactEndTouchEvent &event = contacts.endEvents[i];
    events.contact_end.push_back(contact_of(world, event.shapeIdA, event.shapeIdB));
  }
  events.hits.clear();
  for (int i = 0; i < contacts.hitCount; ++i) {
    const b2ContactHitEvent &event = contacts.hitEvents[i];
    const Contact pair = contact_of(world, event.shapeIdA, event.shapeIdB);
    events.hits.push_back(Hit{.a = pair.a,
                              .b = pair.b,
                              .shape_a = pair.shape_a,
                              .shape_b = pair.shape_b,
                              .point = from_b2(event.point),
                              .normal = from_b2(event.normal),
                              .speed = static_cast<double>(event.approachSpeed)});
  }
}

void publish_sensors(const flecs::world &world, const PhysicsWorld &physics, StepEvents &events) {
  const b2SensorEvents sensors = b2World_GetSensorEvents(b2LoadWorldId(physics.id));
  events.sensor_begin.clear();
  for (int i = 0; i < sensors.beginCount; ++i) {
    const b2SensorBeginTouchEvent &event = sensors.beginEvents[i];
    events.sensor_begin.push_back(overlap_of(world, event.sensorShapeId, event.visitorShapeId));
  }
  events.sensor_end.clear();
  for (int i = 0; i < sensors.endCount; ++i) {
    const b2SensorEndTouchEvent &event = sensors.endEvents[i];
    events.sensor_end.push_back(overlap_of(world, event.sensorShapeId, event.visitorShapeId));
  }
}

uint32_t create_world() {
  b2WorldDef def = b2DefaultWorldDef();
  def.gravity = b2Vec2_zero;
  const b2WorldId id = b2CreateWorld(&def);
  ecs_assert(b2World_IsValid(id), ECS_INVALID_OPERATION, "Box2D allows at most B2_MAX_WORLDS (128) live worlds");
  return b2StoreWorldId(id);
}

}  // namespace

Module::Module(flecs::world &world) {
  world.module<Module>();

  world.import<Components>();

  world.set(PhysicsWorld{.id = create_world(), .pending = {}, .written = {}, .removed = {}});

  // every tick: a handle must be settled before the step simulates it again.
  world.system<PhysicsWorld>("SettlePhysicsHandles")
      .kind(flecs::OnValidate)
      .each([](flecs::iter &it, size_t, PhysicsWorld &physics) { settle_handles(it.world(), physics); });

  // every tick: the simulation itself.
  world.system<const PhysicsWorld, const Settings>("StepPhysics")
      .kind(flecs::OnValidate)
      .each([](flecs::iter &it, size_t, const PhysicsWorld &physics, const Settings &settings) {
        const b2WorldId id = b2LoadWorldId(physics.id);
        b2World_SetGravity(id, bridge::to_b2(settings.gravity));
        b2World_Step(id, static_cast<float>(it.delta_system_time()), settings.sub_steps);
      });

  // every tick: gameplay reads this step's poses and events in PostUpdate.
  world.system<PhysicsWorld, StepEvents>("PublishPhysics")
      .kind(flecs::OnValidate)
      .each([](flecs::iter &it, size_t, PhysicsWorld &physics, StepEvents &events) {
        const flecs::world stage = it.world();
        publish_moves(stage, physics, events);
        physics.written.clear();
        publish_contacts(stage, physics, events);
        publish_sensors(stage, physics, events);
      });
}

}  // namespace vphysics
