#pragma once

#include <flecs.h>

// Physics for one Flecs world: import vphysics::Module once per world. The import registers
// vphysics::Components (the data in components.h, with the Settings singleton: gravity and
// sub-steps) and creates the world's Box2D world (default contact settings), then registers
// the systems below, all in OnValidate, in this order:
//
// | System                 | Work                                                                |
// | ---------------------- | ------------------------------------------------------------------- |
// | `SettlePhysicsHandles` | Destroys bodies and joints created in an earlier frame whose entity |
// |                        | never received the handle (it died before its command merged).      |
// | `StepPhysics`          | One Box2D step of the frame's delta, with Settings' gravity and     |
// |                        | sub-steps.                                                          |
// | `PublishPhysics`       | Writes Motion of moved bodies and fills StepEvents.                 |
//
// Gameplay creates bodies and applies forces in OnUpdate and reads StepEvents from PostUpdate on.
// See docs/physics.md.
namespace vphysics {

struct Module {
  explicit Module(flecs::world &world);
};

}  // namespace vphysics
