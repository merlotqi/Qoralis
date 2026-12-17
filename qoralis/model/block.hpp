#pragma once

#include <cstddef>
#include <vector>

#include "attribute.hpp"
#include "position.hpp"
#include "types.hpp"

namespace qoralis::model {

class PointBlock {
 public:
  PointBlock(std::vector<PointId> ids, PositionColumn positions, std::vector<AttributeColumn> attributes);

  [[nodiscard]] std::size_t size() const noexcept { return ids_.size(); }
  [[nodiscard]] bool empty() const noexcept { return ids_.empty(); }

  [[nodiscard]] const std::vector<PointId>& ids() const noexcept { return ids_; }
  [[nodiscard]] const PositionColumn& positions() const noexcept { return positions_; }
  [[nodiscard]] const std::vector<AttributeColumn>& attributes() const noexcept { return attributes_; }
  [[nodiscard]] const AttributeColumn& attribute(std::size_t index) const;

  [[nodiscard]] const GridBounds& grid_bounds() const noexcept { return grid_bounds_; }

 private:
  std::vector<PointId> ids_;
  PositionColumn positions_;
  std::vector<AttributeColumn> attributes_;
  GridBounds grid_bounds_{};
};

class PointBlockBuilder {
 public:
  PointBlockBuilder(const AttributeSchema& schema, std::size_t point_count, PointId first_id = 0,
                    memory::Allocator* allocator = nullptr);

  [[nodiscard]] std::vector<PointId>& ids() noexcept { return ids_; }
  [[nodiscard]] PositionColumn& positions() noexcept { return positions_; }
  [[nodiscard]] AttributeColumn& attribute(std::size_t index);
  [[nodiscard]] const AttributeColumn& attribute(std::size_t index) const;

  void set_id(std::size_t index, PointId id);
  void set_position(std::size_t index, const Position3i& position);

  PointBlock build();

 private:
  std::vector<PointId> ids_;
  PositionColumn positions_;
  std::vector<AttributeColumn> attributes_;
};

}  // namespace qoralis::model
