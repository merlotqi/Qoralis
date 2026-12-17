#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "types.hpp"

namespace qoralis::model {

// Integer grid positions stored in Structure-of-Arrays form (X[], Y[], Z[]).
class PositionColumn {
 public:
  explicit PositionColumn(std::size_t point_count = 0);

  [[nodiscard]] std::size_t size() const noexcept { return axes_[0].size(); }
  [[nodiscard]] bool empty() const noexcept { return axes_[0].empty(); }

  [[nodiscard]] std::span<const std::int32_t> component(std::size_t axis) const;
  [[nodiscard]] std::span<std::int32_t> component(std::size_t axis);

  [[nodiscard]] std::span<const std::int32_t> x() const noexcept { return {axes_[0].data(), axes_[0].size()}; }
  [[nodiscard]] std::span<const std::int32_t> y() const noexcept { return {axes_[1].data(), axes_[1].size()}; }
  [[nodiscard]] std::span<const std::int32_t> z() const noexcept { return {axes_[2].data(), axes_[2].size()}; }
  [[nodiscard]] std::span<std::int32_t> x() noexcept { return {axes_[0].data(), axes_[0].size()}; }
  [[nodiscard]] std::span<std::int32_t> y() noexcept { return {axes_[1].data(), axes_[1].size()}; }
  [[nodiscard]] std::span<std::int32_t> z() noexcept { return {axes_[2].data(), axes_[2].size()}; }

  [[nodiscard]] Position3i point(std::size_t index) const;
  void set(std::size_t index, const Position3i& position);

 private:
  std::array<std::vector<std::int32_t>, 3> axes_;
};

}  // namespace qoralis::model
