#include "qoralis/model/position.hpp"

#include <limits>

#include "qoralis/core/status.hpp"

namespace qoralis::model {

PositionColumn::PositionColumn(std::size_t point_count, memory::Allocator* allocator) : points_(point_count) {
  if (points_ > std::numeric_limits<std::size_t>::max() / (3 * sizeof(std::int32_t)))
    throw core::Error(core::ErrorCode::OutOfRange, "Position column size overflow");
  buffer_ = memory::Buffer(points_ * 3 * sizeof(std::int32_t), alignof(std::int32_t), allocator);
}

PositionColumn::PositionColumn(const PositionColumn& other)
    : points_(other.points_), buffer_(other.buffer_.clone()) {}

PositionColumn& PositionColumn::operator=(const PositionColumn& other) {
  if (this != &other) {
    points_ = other.points_;
    buffer_ = other.buffer_.clone();
  }
  return *this;
}

std::span<const std::int32_t> PositionColumn::component(std::size_t axis) const {
  if (axis >= 3) throw core::Error(core::ErrorCode::OutOfRange, "Position axis outside range");
  const auto bytes = buffer_.bytes();
  const auto* data = reinterpret_cast<const std::int32_t*>(bytes.data() + axis * points_ * sizeof(std::int32_t));
  return {data, points_};
}

std::span<std::int32_t> PositionColumn::component(std::size_t axis) {
  if (axis >= 3) throw core::Error(core::ErrorCode::OutOfRange, "Position axis outside range");
  auto bytes = buffer_.bytes();
  auto* data = reinterpret_cast<std::int32_t*>(bytes.data() + axis * points_ * sizeof(std::int32_t));
  return {data, points_};
}

Position3i PositionColumn::point(std::size_t index) const {
  if (index >= points_) throw core::Error(core::ErrorCode::OutOfRange, "Point index outside position column");
  const auto xAxis = component(0);
  const auto yAxis = component(1);
  const auto zAxis = component(2);
  return {xAxis[index], yAxis[index], zAxis[index]};
}

void PositionColumn::set(std::size_t index, const Position3i& position) {
  if (index >= points_) throw core::Error(core::ErrorCode::OutOfRange, "Point index outside position column");
  component(0)[index] = position[0];
  component(1)[index] = position[1];
  component(2)[index] = position[2];
}

}  // namespace qoralis::model
