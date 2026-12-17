#include "qoralis/model/pointcloud.hpp"

#include <limits>
#include <utility>

#include "qoralis/core/status.hpp"

namespace qoralis::model {

PointCloud::PointCloud(GridEncoding grid, AttributeSchema schema, std::vector<PointBlock> blocks)
    : grid_(grid), schema_(std::move(schema)), blocks_(std::move(blocks)) {
  if (!grid_.valid()) throw core::Error(core::ErrorCode::InvalidArgument, "Invalid coordinate grid encoding");
  for (const auto& block : blocks_) {
    if (block.attributes().size() != schema_.size())
      throw core::Error(core::ErrorCode::InvalidArgument, "Block attribute count does not match schema");
    for (std::size_t i = 0; i < schema_.size(); ++i) {
      const auto& expected = schema_[i];
      const auto& column = block.attributes()[i];
      if (column.type() != expected.type || column.component_count() != expected.components)
        throw core::Error(core::ErrorCode::InvalidArgument, "Block attribute does not match schema");
      if (column.size() != block.size())
        throw core::Error(core::ErrorCode::InvalidArgument, "Block attribute count mismatch");
    }
    if (point_count_ > std::numeric_limits<std::size_t>::max() - block.size())
      throw core::Error(core::ErrorCode::OutOfRange, "Point cloud point count overflow");
    point_count_ += block.size();
  }
}

std::optional<GridBounds> PointCloud::grid_bounds() const noexcept {
  if (blocks_.empty()) return std::nullopt;
  GridBounds bounds = blocks_.front().grid_bounds();
  for (std::size_t i = 1; i < blocks_.size(); ++i) {
    const auto& other = blocks_[i].grid_bounds();
    for (std::size_t k = 0; k < 3; ++k) {
      if (other.min[k] < bounds.min[k]) bounds.min[k] = other.min[k];
      if (other.max[k] > bounds.max[k]) bounds.max[k] = other.max[k];
    }
  }
  return bounds;
}

std::optional<WorldBounds> PointCloud::bounds() const noexcept {
  const auto grid_bounds = this->grid_bounds();
  if (!grid_bounds) return std::nullopt;
  return WorldBounds{grid_.decode(grid_bounds->min), grid_.decode(grid_bounds->max)};
}

Position3d PointCloud::world_position(std::size_t block_index, std::size_t point_index) const {
  if (block_index >= blocks_.size())
    throw core::Error(core::ErrorCode::OutOfRange, "Block index outside point cloud");
  const auto& block = blocks_[block_index];
  return grid_.decode(block.positions().point(point_index));
}

}  // namespace qoralis::model
