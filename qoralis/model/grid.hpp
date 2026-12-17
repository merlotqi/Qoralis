#pragma once

#include "types.hpp"

namespace qoralis::model {

// Maps integer grid coordinates to world coordinates:
//   world = offset + gridPosition * scale
struct GridEncoding {
  Position3d offset{0.0, 0.0, 0.0};
  Position3d scale{1.0, 1.0, 1.0};

  [[nodiscard]] bool valid() const noexcept;
  [[nodiscard]] Position3d decode(const Position3i& position) const noexcept;

  bool operator==(const GridEncoding&) const = default;
};

}  // namespace qoralis::model
