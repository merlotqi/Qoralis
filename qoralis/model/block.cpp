#include "qoralis/model/block.hpp"

#include <limits>
#include <utility>

#include "qoralis/core/status.hpp"

namespace qoralis::model {

PointBlock::PointBlock(std::vector<PointId> ids, PositionColumn positions, std::vector<AttributeColumn> attributes)
    : ids_(std::move(ids)), positions_(std::move(positions)), attributes_(std::move(attributes)) {
  if (ids_.empty()) throw core::Error(core::ErrorCode::InvalidArgument, "Point block must not be empty");
  if (positions_.size() != ids_.size())
    throw core::Error(core::ErrorCode::InvalidArgument, "Position count does not match point IDs");
  for (const auto& attribute : attributes_) {
    if (attribute.size() != ids_.size())
      throw core::Error(core::ErrorCode::InvalidArgument, "Attribute count does not match point IDs");
  }
  Position3i minimum = positions_.point(0);
  Position3i maximum = minimum;
  for (std::size_t i = 1; i < ids_.size(); ++i) {
    const auto position = positions_.point(i);
    for (std::size_t k = 0; k < 3; ++k) {
      if (position[k] < minimum[k]) minimum[k] = position[k];
      if (position[k] > maximum[k]) maximum[k] = position[k];
    }
  }
  grid_bounds_ = {minimum, maximum};
}

const AttributeColumn& PointBlock::attribute(std::size_t index) const {
  if (index >= attributes_.size())
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute index outside block");
  return attributes_[index];
}

PointBlockBuilder::PointBlockBuilder(const AttributeSchema& schema, std::size_t point_count, PointId first_id,
                                     memory::Allocator* allocator) {
  if (point_count == 0)
    throw core::Error(core::ErrorCode::InvalidArgument, "Point block must not be empty");
  if (point_count - 1 > std::numeric_limits<PointId>::max() - first_id)
    throw core::Error(core::ErrorCode::OutOfRange, "Point ID range overflow");
  ids_.resize(point_count);
  for (std::size_t i = 0; i < point_count; ++i) ids_[i] = first_id + i;
  positions_ = PositionColumn(point_count, allocator);
  attributes_.reserve(schema.size());
  for (const auto& attribute : schema.attributes())
    attributes_.emplace_back(attribute, point_count, allocator);
}

AttributeColumn& PointBlockBuilder::attribute(std::size_t index) {
  if (index >= attributes_.size())
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute index outside block");
  return attributes_[index];
}

const AttributeColumn& PointBlockBuilder::attribute(std::size_t index) const {
  if (index >= attributes_.size())
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute index outside block");
  return attributes_[index];
}

void PointBlockBuilder::set_id(std::size_t index, PointId id) {
  if (index >= ids_.size()) throw core::Error(core::ErrorCode::OutOfRange, "Point index outside block");
  ids_[index] = id;
}

void PointBlockBuilder::set_position(std::size_t index, const Position3i& position) {
  positions_.set(index, position);
}

PointBlock PointBlockBuilder::build() {
  return PointBlock(std::move(ids_), std::move(positions_), std::move(attributes_));
}

}  // namespace qoralis::model
