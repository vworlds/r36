#include "vphysics/queries.h"

#include "box2d_bridge.h"
#include "vphysics/components.h"

#include <box2d/box2d.h>
#include <flecs.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace vphysics {

namespace {

using bridge::entity_of;
using bridge::from_b2;
using bridge::shape_of;
using bridge::to_b2;
using bridge::to_float;

// Box2D's cast callback protocol: -1 ignores the shape, the hit fraction clips the cast to it, 1
// keeps the full length.
constexpr float IGNORE = -1.0F;
constexpr float CONTINUE = 1.0F;

struct CastContext {
  const flecs::world *world = nullptr;
  std::vector<CastHit> hits;
  bool closest = false;
};

float collect_cast(b2ShapeId shape, b2Pos point, b2Vec2 normal, float fraction, void *context) {
  auto &cast = *static_cast<CastContext *>(context);
  const flecs::entity entity = entity_of(*cast.world, shape);
  if (!entity) {
    return IGNORE;
  }
  CastHit hit{.entity = entity,
              .shape = shape_of(shape),
              .sensor = b2Shape_IsSensor(shape),
              .point = from_b2(point),
              .normal = from_b2(normal),
              .fraction = static_cast<double>(fraction)};
  if (cast.closest) {
    cast.hits.assign(1, hit);
    return fraction;
  }
  cast.hits.push_back(hit);
  return CONTINUE;
}

struct OverlapContext {
  const flecs::world *world = nullptr;
  std::vector<Overlap> overlaps;
};

bool collect_overlap(b2ShapeId shape, void *context) {
  auto &overlap = *static_cast<OverlapContext *>(context);
  const flecs::entity entity = entity_of(*overlap.world, shape);
  if (entity) {
    overlap.overlaps.push_back({.entity = entity, .shape = shape_of(shape), .sensor = b2Shape_IsSensor(shape)});
  }
  return true;
}

// Box2D reports hits in tree order; sort them so callers see the nearest first, ties by shape.
void sort_by_fraction(std::vector<CastHit> &hits) {
  std::ranges::stable_sort(hits, [](const CastHit &a, const CastHit &b) {
    if (a.fraction != b.fraction) {
      return a.fraction < b.fraction;
    }
    return a.shape.id < b.shape.id;
  });
}

b2QueryFilter to_b2(QueryFilter filter) { return {.categoryBits = filter.category, .maskBits = filter.mask}; }

b2ShapeProxy to_b2(const QueryShape &shape) {
  std::array<b2Vec2, B2_MAX_POLYGON_VERTICES> points{};
  for (int i = 0; i < shape.count; ++i) {
    points.at(static_cast<size_t>(i)) = to_b2(shape.points.at(static_cast<size_t>(i)));
  }
  return b2MakeProxy(points.data(), shape.count, to_float(shape.radius));
}

std::optional<CastHit> first(const std::vector<CastHit> &hits) {
  if (hits.empty()) {
    return std::nullopt;
  }
  return hits.front();
}

}  // namespace

QueryShape circle_shape(Vec2 center, double radius) {
  QueryShape shape;
  shape.points[0] = center;
  shape.count = 1;
  shape.radius = radius;
  return shape;
}

QueryShape box_shape(Vec2 center, double half_width, double half_height, double angle) {
  const double c = std::cos(angle);
  const double s = std::sin(angle);
  const std::array<Vec2, 4> corners = {{
      {-half_width, -half_height},
      {half_width, -half_height},
      {half_width, half_height},
      {-half_width, half_height},
  }};
  QueryShape shape;
  for (size_t i = 0; i < corners.size(); ++i) {
    const Vec2 corner = corners.at(i);
    shape.points.at(i) = {center.x + c * corner.x - s * corner.y, center.y + s * corner.x + c * corner.y};
  }
  shape.count = static_cast<int>(corners.size());
  return shape;
}

std::vector<CastHit> ray_cast_all(const flecs::world &world, Vec2 from, Vec2 to, QueryFilter filter) {
  CastContext context{.world = &world, .hits = {}, .closest = false};
  b2World_CastRay(bridge::world_id(world), to_b2(from), to_b2(to - from), to_b2(filter), collect_cast, &context);
  sort_by_fraction(context.hits);
  return context.hits;
}

std::optional<CastHit> ray_cast_closest(const flecs::world &world, Vec2 from, Vec2 to, QueryFilter filter) {
  CastContext context{.world = &world, .hits = {}, .closest = true};
  b2World_CastRay(bridge::world_id(world), to_b2(from), to_b2(to - from), to_b2(filter), collect_cast, &context);
  return first(context.hits);
}

std::vector<CastHit> shape_cast_all(const flecs::world &world, const QueryShape &shape, Vec2 translation,
                                    QueryFilter filter) {
  CastContext context{.world = &world, .hits = {}, .closest = false};
  const b2ShapeProxy proxy = to_b2(shape);
  b2World_CastShape(bridge::world_id(world), b2Pos_zero, &proxy, to_b2(translation), to_b2(filter), collect_cast,
                    &context);
  sort_by_fraction(context.hits);
  return context.hits;
}

std::optional<CastHit> shape_cast_closest(const flecs::world &world, const QueryShape &shape, Vec2 translation,
                                          QueryFilter filter) {
  CastContext context{.world = &world, .hits = {}, .closest = true};
  const b2ShapeProxy proxy = to_b2(shape);
  b2World_CastShape(bridge::world_id(world), b2Pos_zero, &proxy, to_b2(translation), to_b2(filter), collect_cast,
                    &context);
  return first(context.hits);
}

std::vector<Overlap> overlap_aabb(const flecs::world &world, Vec2 min, Vec2 max, QueryFilter filter) {
  OverlapContext context{.world = &world, .overlaps = {}};
  const b2AABB box{.lowerBound = to_b2(min), .upperBound = to_b2(max)};
  b2World_OverlapAABB(bridge::world_id(world), b2Pos_zero, box, to_b2(filter), collect_overlap, &context);
  return context.overlaps;
}

std::vector<Overlap> overlap_shape(const flecs::world &world, const QueryShape &shape, QueryFilter filter) {
  OverlapContext context{.world = &world, .overlaps = {}};
  const b2ShapeProxy proxy = to_b2(shape);
  b2World_OverlapShape(bridge::world_id(world), b2Pos_zero, &proxy, to_b2(filter), collect_overlap, &context);
  return context.overlaps;
}

}  // namespace vphysics
