#pragma once

#include <vector>

#include "block.hpp"
#include "grid.hpp"
#include "types.hpp"

namespace qoralis::model {

// Uniforms for a GPU floating-origin frame. The shader reconstructs local
// float positions from the int32 grid buffer without passing global coordinates
// through a float matrix:
//   local = vec3(gridPosition - reference) * scale + base
struct LocalFrameUniforms {
  Position3i reference{};
  Position3f scale{};
  Position3f base{};
};

class LocalFrame {
 public:
  LocalFrame(const GridEncoding& grid, const Position3d& world_origin);
  LocalFrame(const GridEncoding& grid, const Position3d& world_origin, const GridBounds& block_bounds);

  [[nodiscard]] const LocalFrameUniforms& uniforms() const noexcept { return uniforms_; }

  [[nodiscard]] Position3f to_local(const Position3i& position) const noexcept;
  [[nodiscard]] std::vector<Position3f> local_positions(const PointBlock& block) const;

 private:
  LocalFrameUniforms uniforms_{};
};

}  // namespace qoralis::model
