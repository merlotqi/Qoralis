#include "qoralis/model/grid.hpp"

#include <cmath>

namespace qoralis::model {
namespace {
constexpr double kInt32Bound = 2147483648.0;
}

bool GridEncoding::valid() const noexcept {
  for (std::size_t k = 0; k < 3; ++k) {
    if (!std::isfinite(offset[k]) || !std::isfinite(scale[k]) || !(scale[k] > 0.0)) return false;
    if (!std::isfinite(std::abs(offset[k]) + scale[k] * kInt32Bound)) return false;
  }
  return true;
}

Position3d GridEncoding::decode(const Position3i& position) const noexcept {
  Position3d world{};
  for (std::size_t k = 0; k < 3; ++k) world[k] = offset[k] + static_cast<double>(position[k]) * scale[k];
  return world;
}

}  // namespace qoralis::model
