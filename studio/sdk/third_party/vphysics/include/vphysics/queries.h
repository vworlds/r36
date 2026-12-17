#pragma once

#include "vphysics/vec2.h"
#include "vphysics/categories.h"
#include "vphysics/components.h"

#include <flecs.h>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// Read-only questions to a world's Box2D world, answered with entities. Hits on shapes whose entity
// is gone are left out. Queries never wake, move or create anything.
namespace vphysics {

/// A query's filter. Box2D tests it both ways, so its own category is every bit by default: no
/// shape's mask hides the query.
struct QueryFilter {
  uint64_t category = CAT_ALL;  // what the query is
  uint64_t mask = CAT_ALL;      // what the query sees
};

/// A convex shape for overlap and cast queries: up to 8 points (world frame) rounded by `radius`.
/// Build it with circle_shape or box_shape.
struct QueryShape {
  std::array<Vec2, 8> points{};
  int count = 0;
  double radius = 0.0;  // metres
};

/// A ray or shape cast hit.
struct CastHit {
  flecs::entity entity;  // owner of the hit shape's body
  Shape shape;
  bool sensor = false;    // the hit shape is a sensor (a trigger, not a solid)
  Vec2 point;             // metres, world; first contact
  Vec2 normal;            // unit surface normal; zero when a shape cast starts overlapping
  double fraction = 0.0;  // of the translation, in [0, 1]; 0 when a shape cast starts overlapping
};

/// A shape found by an overlap query.
struct Overlap {
  flecs::entity entity;  // owner of the shape's body
  Shape shape;
  bool sensor = false;  // the shape is a sensor
};

/// A circle of `radius` metres centred at `center`.
QueryShape circle_shape(Vec2 center, double radius);

/// A box of half-extents `half_width` x `half_height` metres centred at `center`, rotated by
/// `angle` radians.
QueryShape box_shape(Vec2 center, double half_width, double half_height, double angle);

/// Every shape the ray from `from` to `to` crosses, closest first.
std::vector<CastHit> ray_cast_all(const flecs::world &world, Vec2 from, Vec2 to, QueryFilter filter = {});

/// The closest shape the ray from `from` to `to` crosses.
std::optional<CastHit> ray_cast_closest(const flecs::world &world, Vec2 from, Vec2 to, QueryFilter filter = {});

/// Every shape `shape` touches when swept by `translation`, closest first. A zero translation asks
/// which shapes it touches where it stands (fraction 0).
std::vector<CastHit> shape_cast_all(const flecs::world &world, const QueryShape &shape, Vec2 translation,
                                    QueryFilter filter = {});

/// The first shape `shape` touches when swept by `translation`.
std::optional<CastHit> shape_cast_closest(const flecs::world &world, const QueryShape &shape, Vec2 translation,
                                          QueryFilter filter = {});

/// Every shape whose bounding box overlaps the box from `min` to `max`. Broad phase: it can report
/// shapes that do not overlap the box itself.
std::vector<Overlap> overlap_aabb(const flecs::world &world, Vec2 min, Vec2 max, QueryFilter filter = {});

/// Every shape that overlaps `shape` exactly.
std::vector<Overlap> overlap_shape(const flecs::world &world, const QueryShape &shape, QueryFilter filter = {});

}  // namespace vphysics
