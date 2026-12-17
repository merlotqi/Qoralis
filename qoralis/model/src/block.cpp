#include "qoralis/model/block.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace qoralis::model {

PointBlock::PointBlock(std::vector<PointId> ids, PositionColumn positions, std::vector<AttributeColumn> attributes)
    : ids_(std::move(ids)), positions_(std::move(positions)), attributes_(std::move(attributes)) {
  if (ids_.empty()) throw std::invalid_argument("Point block must not be empty");
  if (positions_.size() != ids_.size()) throw std::invalid_argument("Position count does not match point IDs");
  for (const auto& attribute : attributes_) {
    if (attribute.size() != ids_.size()) throw std::invalid_argument("Attribute count does not match point IDs");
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

const AttributeColumn& PointBlock::attribute(std::size_t index) const { return attributes_.at(index); }

PointBlockBuilder::PointBlockBuilder(const AttributeSchema& schema, std::size_t point_count, PointId first_id) {
  if (point_count == 0) throw std::invalid_argument("Point block must not be empty");
  if (point_count - 1 > std::numeric_limits<PointId>::max() - first_id)
    throw std::overflow_error("Point ID range overflow");
  ids_.resize(point_count);
  for (std::size_t i = 0; i < point_count; ++i) ids_[i] = first_id + i;
  positions_ = PositionColumn(point_count);
  attributes_.reserve(schema.size());
  for (const auto& attribute : schema.attributes()) attributes_.emplace_back(attribute, point_count);
}

AttributeColumn& PointBlockBuilder::attribute(std::size_t index) { return attributes_.at(index); }

const AttributeColumn& PointBlockBuilder::attribute(std::size_t index) const { return attributes_.at(index); }

void PointBlockBuilder::set_id(std::size_t index, PointId id) { ids_.at(index) = id; }

void PointBlockBuilder::set_position(std::size_t index, const Position3i& position) {
  positions_.set(index, position);
}

PointBlock PointBlockBuilder::build() {
  return PointBlock(std::move(ids_), std::move(positions_), std::move(attributes_));
}

}  // namespace qoralis::model
