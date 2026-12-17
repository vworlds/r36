#pragma once

// The 2D vector of vphysics' API: metres (or metres/second, newtons...) in double precision. Box2D computes in
// float; values cross in one place (src/box2d_bridge.h). A game that has its own double vector type can convert
// at its boundary, or alias this one.
namespace vphysics {

struct Vec2 {
  double x = 0.0;
  double y = 0.0;
};

constexpr Vec2 operator-(const Vec2 &a, const Vec2 &b) noexcept { return Vec2{a.x - b.x, a.y - b.y}; }
constexpr Vec2 operator+(const Vec2 &a, const Vec2 &b) noexcept { return Vec2{a.x + b.x, a.y + b.y}; }
constexpr Vec2 operator*(const Vec2 &a, double scale) noexcept { return Vec2{a.x * scale, a.y * scale}; }
constexpr bool operator==(const Vec2 &a, const Vec2 &b) noexcept { return a.x == b.x && a.y == b.y; }
constexpr bool operator!=(const Vec2 &a, const Vec2 &b) noexcept { return !(a == b); }

}  // namespace vphysics
