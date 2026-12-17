#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "attribute.hpp"
#include "block.hpp"
#include "grid.hpp"
#include "types.hpp"

namespace qoralis::model {

// Pure point-cloud core model: a grid encoding, a self-describing attribute
// schema and one or more point blocks carrying stable point IDs.
class PointCloud {
 public:
  PointCloud(GridEncoding grid, AttributeSchema schema, std::vector<PointBlock> blocks = {});

  PointCloud(const PointCloud&) = delete;
  PointCloud& operator=(const PointCloud&) = delete;
  PointCloud(PointCloud&&) noexcept = default;
  PointCloud& operator=(PointCloud&&) noexcept = default;

  [[nodiscard]] const GridEncoding& grid() const noexcept { return grid_; }
  [[nodiscard]] const AttributeSchema& schema() const noexcept { return schema_; }
  [[nodiscard]] const std::vector<PointBlock>& blocks() const noexcept { return blocks_; }

  [[nodiscard]] std::size_t block_count() const noexcept { return blocks_.size(); }
  [[nodiscard]] std::size_t point_count() const noexcept { return point_count_; }
  [[nodiscard]] bool empty() const noexcept { return point_count_ == 0; }

  [[nodiscard]] std::optional<GridBounds> grid_bounds() const noexcept;
  [[nodiscard]] std::optional<WorldBounds> bounds() const noexcept;

  [[nodiscard]] Position3d world_position(std::size_t block_index, std::size_t point_index) const;

 private:
  GridEncoding grid_;
  AttributeSchema schema_;
  std::vector<PointBlock> blocks_;
  std::size_t point_count_ = 0;
};

}  // namespace qoralis::model
