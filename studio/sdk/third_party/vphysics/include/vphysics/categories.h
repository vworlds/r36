#pragma once

#include <cstdint>

// Collision filtering. A shape's filter is {category, mask}; two shapes touch when each one's category is in the
// other's mask. Games name their own categories (bits), e.g.
//   inline constexpr uint64_t CAT_PLAYER = 1U << 0U;
//   inline constexpr uint64_t CAT_ENEMY = 1U << 1U;
namespace vphysics {

/// Every category: a query filter's own category, so no shape's mask hides it.
inline constexpr uint64_t CAT_ALL = ~uint64_t{0};

}  // namespace vphysics
