#include "qoralis/model/local_frame.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "qoralis/core/status.hpp"

namespace qoralis::model {
namespace {
constexpr double kMinGrid = static_cast<double>(std::numeric_limits<std::int32_t>::min());
constexpr double kMaxGrid = static_cast<double>(std::numeric_limits<std::int32_t>::max());

Position3i choose_reference(const GridEncoding& grid, const Position3d& origin, const GridBounds* bounds) {
  Position3i reference{};
  for (std::size_t k = 0; k < 3; ++k) {
    if (!std::isfinite(origin[k]))
      throw core::Error(core::ErrorCode::InvalidArgument, "World origin must be finite");
    const double grid_origin = (origin[k] - grid.offset[k]) / grid.scale[k];
    const double clamped = std::clamp(grid_origin, kMinGrid, kMaxGrid);
    auto coordinate = static_cast<std::int32_t>(std::llround(clamped));
    if (bounds) coordinate = std::clamp(coordinate, bounds->min[k], bounds->max[k]);
    reference[k] = coordinate;
  }
  return reference;
}
}  // namespace

LocalFrame::LocalFrame(const GridEncoding& grid, const Position3d& world_origin) {
  if (!grid.valid()) throw core::Error(core::ErrorCode::InvalidArgument, "Invalid coordinate grid encoding");
  const auto reference = choose_reference(grid, world_origin, nullptr);
  const auto decoded = grid.decode(reference);
  uniforms_.reference = reference;
  for (std::size_t k = 0; k < 3; ++k) {
    uniforms_.scale[k] = static_cast<float>(grid.scale[k]);
    uniforms_.base[k] = static_cast<float>(decoded[k] - world_origin[k]);
  }
}

LocalFrame::LocalFrame(const GridEncoding& grid, const Position3d& world_origin, const GridBounds& block_bounds) {
  if (!grid.valid()) throw core::Error(core::ErrorCode::InvalidArgument, "Invalid coordinate grid encoding");
  for (std::size_t k = 0; k < 3; ++k) {
    if (block_bounds.min[k] > block_bounds.max[k])
      throw core::Error(core::ErrorCode::InvalidArgument, "Invalid block bounds");
  }
  const auto reference = choose_reference(grid, world_origin, &block_bounds);
  const auto decoded = grid.decode(reference);
  uniforms_.reference = reference;
  for (std::size_t k = 0; k < 3; ++k) {
    uniforms_.scale[k] = static_cast<float>(grid.scale[k]);
    uniforms_.base[k] = static_cast<float>(decoded[k] - world_origin[k]);
  }
}

Position3f LocalFrame::to_local(const Position3i& position) const noexcept {
  Position3f local{};
  for (std::size_t k = 0; k < 3; ++k) {
    const auto delta = static_cast<double>(static_cast<std::int64_t>(position[k]) -
                                           static_cast<std::int64_t>(uniforms_.reference[k]));
    local[k] = static_cast<float>(delta) * uniforms_.scale[k] + uniforms_.base[k];
  }
  return local;
}

std::vector<Position3f> LocalFrame::local_positions(const PointBlock& block) const {
  std::vector<Position3f> local;
  local.reserve(block.size());
  for (std::size_t i = 0; i < block.size(); ++i) local.push_back(to_local(block.positions().point(i)));
  return local;
}

}  // namespace qoralis::model
