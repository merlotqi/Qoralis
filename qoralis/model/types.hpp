#pragma once

#include <array>
#include <cstdint>

namespace qoralis::model {

using PointId = std::uint64_t;

using Position3i = std::array<std::int32_t, 3>;
using Position3f = std::array<float, 3>;
using Position3d = std::array<double, 3>;

struct GridBounds {
  Position3i min{};
  Position3i max{};

  bool operator==(const GridBounds&) const = default;
};

struct WorldBounds {
  Position3d min{};
  Position3d max{};

  bool operator==(const WorldBounds&) const = default;
};

}  // namespace qoralis::model
