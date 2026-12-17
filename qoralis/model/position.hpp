#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "qoralis/memory/buffer.hpp"
#include "qoralis/model/types.hpp"

namespace qoralis::model {

// Integer grid positions stored in Structure-of-Arrays form (X[], Y[], Z[]).
class PositionColumn {
 public:
  explicit PositionColumn(std::size_t point_count = 0, memory::Allocator* allocator = nullptr);

  PositionColumn(const PositionColumn& other);
  PositionColumn& operator=(const PositionColumn& other);
  PositionColumn(PositionColumn&&) noexcept = default;
  PositionColumn& operator=(PositionColumn&&) noexcept = default;
  ~PositionColumn() = default;

  [[nodiscard]] std::size_t size() const noexcept { return points_; }
  [[nodiscard]] bool empty() const noexcept { return points_ == 0; }

  [[nodiscard]] std::span<const std::int32_t> component(std::size_t axis) const;
  [[nodiscard]] std::span<std::int32_t> component(std::size_t axis);

  [[nodiscard]] std::span<const std::int32_t> x() const noexcept { return component(0); }
  [[nodiscard]] std::span<const std::int32_t> y() const noexcept { return component(1); }
  [[nodiscard]] std::span<const std::int32_t> z() const noexcept { return component(2); }
  [[nodiscard]] std::span<std::int32_t> x() noexcept { return component(0); }
  [[nodiscard]] std::span<std::int32_t> y() noexcept { return component(1); }
  [[nodiscard]] std::span<std::int32_t> z() noexcept { return component(2); }

  [[nodiscard]] Position3i point(std::size_t index) const;
  void set(std::size_t index, const Position3i& position);

 private:
  std::size_t points_ = 0;
  memory::Buffer buffer_;
};

}  // namespace qoralis::model
