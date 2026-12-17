#include "vphysics/bodies.h"
#include "box2d_bridge.h"

#include <algorithm>
#include <cmath>
#include <vector>
#include <stdexcept>

namespace vphysics {
double solid_extent(flecs::entity entity) {
  const auto body = bridge::body_id(entity);
  if (B2_IS_NULL(body))
    return 0;
  std::vector<b2ShapeId> shapes(static_cast<size_t>(b2Body_GetShapeCount(body)));
  b2Body_GetShapes(body, shapes.data(), static_cast<int>(shapes.size()));
  double radius = 0;
  const auto include = [&radius](b2Vec2 point, double skin = 0) {
    radius = std::max(radius, std::hypot(static_cast<double>(point.x), static_cast<double>(point.y)) + skin);
  };
  for (const auto shape : shapes) {
    if (b2Shape_IsSensor(shape))
      continue;
    switch (b2Shape_GetType(shape)) {
      case b2_circleShape: {
        const auto circle = b2Shape_GetCircle(shape);
        include(circle.center, circle.radius);
        break;
      }
      case b2_polygonShape: {
        const auto polygon = b2Shape_GetPolygon(shape);
        for (int index = 0; index < polygon.count; ++index)
          include(polygon.vertices[index], polygon.radius);
        break;
      }
      case b2_capsuleShape: {
        const auto capsule = b2Shape_GetCapsule(shape);
        include(capsule.center1, capsule.radius);
        include(capsule.center2, capsule.radius);
        break;
      }
      case b2_segmentShape: {
        const auto segment = b2Shape_GetSegment(shape);
        include(segment.point1);
        include(segment.point2);
        break;
      }
      case b2_chainSegmentShape: {
        const auto segment = b2Shape_GetChainSegment(shape).segment;
        include(segment.point1);
        include(segment.point2);
        break;
      }
      case b2_shapeTypeCount:
        throw std::runtime_error("invalid physics shape type in solid extent");
    }
  }
  return radius;
}

Vec2 mass_center(flecs::entity entity) {
  const auto body = bridge::body_id(entity);
  if (B2_IS_NULL(body))
    return {};
  const b2MassData mass = b2Body_GetMassData(body);
  return bridge::from_b2(mass.center);
}
}  // namespace vphysics
