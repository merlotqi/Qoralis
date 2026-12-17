#include "qoralis/model/position.hpp"

#include <stdexcept>

namespace qoralis::model {

PositionColumn::PositionColumn(std::size_t point_count) {
  for (auto& axis : axes_) axis.assign(point_count, 0);
}

std::span<const std::int32_t> PositionColumn::component(std::size_t axis) const {
  if (axis >= 3) throw std::out_of_range("Position axis outside range");
  return {axes_[axis].data(), axes_[axis].size()};
}

std::span<std::int32_t> PositionColumn::component(std::size_t axis) {
  if (axis >= 3) throw std::out_of_range("Position axis outside range");
  return {axes_[axis].data(), axes_[axis].size()};
}

Position3i PositionColumn::point(std::size_t index) const {
  if (index >= size()) throw std::out_of_range("Point index outside position column");
  return {axes_[0][index], axes_[1][index], axes_[2][index]};
}

void PositionColumn::set(std::size_t index, const Position3i& position) {
  if (index >= size()) throw std::out_of_range("Point index outside position column");
  for (std::size_t k = 0; k < 3; ++k) axes_[k][index] = position[k];
}

}  // namespace qoralis::model
