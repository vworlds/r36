#pragma once

// Private to sr_physics: the only place Box2D types meet the game's types. Public headers never
// include it.
//
// Rounding rule: a Box2D float widened to double is exact; a double narrowed to float rounds to
// nearest (static_cast under the default IEEE rounding mode). Every value crosses once, here.

#include "vphysics/vec2.h"
#include "vphysics/components.h"

#include <box2d/box2d.h>
#include <flecs.h>

namespace vphysics::bridge {

inline float to_float(double value) { return static_cast<float>(value); }

inline b2Vec2 to_b2(Vec2 value) { return {to_float(value.x), to_float(value.y)}; }

inline Vec2 from_b2(b2Vec2 value) { return {static_cast<double>(value.x), static_cast<double>(value.y)}; }

inline Shape shape_of(b2ShapeId id) { return Shape{.id = b2StoreShapeId(id)}; }

inline b2ShapeId shape_id(Shape shape) { return b2LoadShapeId(shape.id); }

/// The Box2D world of `world`'s physics module, after destroy_removed_bodies: a world query never
/// sees a removed body.
b2WorldId world_id(const flecs::world &world);

/// Destroys the bodies whose Body was removed (PhysicsWorld::removed) in body-index order, so the
/// ids and sensor slots Box2D recycles do not depend on the order a merge removed them in. Runs
/// before every world access: body creation, world queries, counters and the step.
void destroy_removed_bodies(PhysicsWorld &physics);

/// The entity's live body: its Body component, or a body create_body made this frame whose
/// component is still queued. b2_nullBodyId when there is none.
b2BodyId body_id(flecs::entity entity);

/// Apply the same shape-derived mass-centre correction as normal shape creation.
void correct_mass_center(flecs::entity entity);

/// The live entity owning `body`, including one whose Body is still queued, or a null entity.
flecs::entity entity_of(const flecs::world &world, b2BodyId body);

/// The live entity owning the body of `shape`, or a null entity.
flecs::entity entity_of(const flecs::world &world, b2ShapeId shape);

}  // namespace vphysics::bridge
