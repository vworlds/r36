#pragma once

#include "vphysics/bodies.h"

#include <memory>
#include <cstddef>

namespace vphysics {

namespace detail {
struct BodyState;
struct JointState;
}  // namespace detail

/// Detached, immutable physics values. These snapshots contain no live Box2D handles.
struct BodySnapshot {
  std::shared_ptr<const detail::BodyState> state;
};
struct JointSnapshot {
  std::shared_ptr<const detail::JointState> state;
};

/// Capture current declarative state without modifying the source. Missing resources throw.
BodySnapshot capture_body(flecs::entity entity);
JointSnapshot capture_joint(flecs::entity entity);
/// Restore bodies first, then shapes, then velocity/spin, then joints. Translation is in metres.
void restore_body(flecs::entity entity, const BodySnapshot &snapshot, Vec2 translation);
void restore_shapes(flecs::entity entity, const BodySnapshot &snapshot);
void restore_velocity(flecs::entity entity, const BodySnapshot &snapshot);
void restore_joint(flecs::entity entity, flecs::entity a, flecs::entity b, const JointSnapshot &snapshot);
struct ScratchMark {
  size_t pending = 0;
  size_t written = 0;
};
/// Records append-only scratch lengths between ticks; rollback truncates only its own suffix.
ScratchMark snapshot_scratch(flecs::world &world);
void discard_snapshot_scratch(flecs::world &world, ScratchMark mark);

}  // namespace vphysics
