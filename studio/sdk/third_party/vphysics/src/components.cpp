#include "vphysics/components.h"

#include <box2d/box2d.h>

namespace vphysics {

namespace {

void destroy_world(PhysicsWorld &physics) {
  const b2WorldId id = b2LoadWorldId(physics.id);
  if (b2World_IsValid(id)) {
    b2DestroyWorld(id);
  }
  physics.id = 0;
  physics.pending.clear();
  physics.written.clear();
  physics.removed.clear();
}

// A body id does not name its world's generation: after the world is destroyed, a new world in
// the same slot could accept a stale id. Check the world first.
void destroy_body(Body &body) {
  const b2BodyId id = b2LoadBodyId(body.id);
  if (b2World_IsValid(b2LoadWorldId(body.world)) && b2Body_IsValid(id)) {
    b2DestroyBody(id);
  }
  body.id = 0;
}

// Queues the body for destruction in body-index order (PhysicsWorld::removed). At world teardown,
// or when the body's Box2D world is not this world's, order no longer matters: destroy it now.
void remove_body(flecs::entity entity, Body &body) {
  const flecs::world world = entity.world();
  PhysicsWorld *physics = ecs_is_fini(world) ? nullptr : world.try_get_mut<PhysicsWorld>();
  if (physics != nullptr && physics->id == body.world && b2World_IsValid(b2LoadWorldId(body.world)) &&
      b2Body_IsValid(b2LoadBodyId(body.id))) {
    physics->removed.push_back(body.id);
    // A body made this frame is also pending: it is no longer the entity's body.
    std::erase_if(physics->pending, [&body](const PendingHandle &handle) { return handle.body == body.id; });
    body.id = 0;
    return;
  }
  destroy_body(body);
}

void destroy_joint(Joint &joint) {
  // A joint dies with either of its bodies, so it may already be gone.
  const b2JointId id = b2LoadJointId(joint.id);
  if (b2World_IsValid(b2LoadWorldId(joint.world)) && b2Joint_IsValid(id)) {
    b2DestroyJoint(id);
  }
  joint.id = 0;
}

}  // namespace

Components::Components(flecs::world &world) {
  world.module<Components>();

  // The Box2D world is a non-ECS resource: the hook frees it on removal and at world teardown,
  // where no system runs. Creating it is the full module's job (module.cpp).
  world.component<PhysicsWorld>().on_remove([](PhysicsWorld &physics) { destroy_world(physics); });
  world.component<PhysicsWorld>().add(flecs::Singleton);
  world.component<Body>().on_remove([](flecs::entity entity, Body &body) { remove_body(entity, body); });
  world.component<Joint>().on_remove([](Joint &joint) { destroy_joint(joint); });
  // Fragmenting, though the targets are runtime bodies: a joint dies with either body, and joint
  // entities can be targets themselves, so a DontFragment Delete would hit the Flecs 4.2 cleanup
  // hazard (a DontFragment (OnDeleteTarget, Delete) source is deleted without cleaning up what
  // targets it).
  world.component<JointBodyA>()
      .add(flecs::Relationship)
      .add(flecs::Exclusive)
      .add(flecs::OnDeleteTarget, flecs::Delete);
  world.component<JointBodyB>()
      .add(flecs::Relationship)
      .add(flecs::Exclusive)
      .add(flecs::OnDeleteTarget, flecs::Delete);
  world.component<Motion>();
  world.component<StepEvents>().add(flecs::Singleton);
  world.component<Settings>().add(flecs::Singleton);
  world.set(Settings{});
  // Set here, not by the full module: a reader's `const StepEvents` term must match (with no
  // events) in a world that imports only the data, never match nothing silently.
  world.set(StepEvents{});
}

}  // namespace vphysics
