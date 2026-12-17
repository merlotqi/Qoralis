#pragma once

#include <compare>
#include <cstdint>
#include <string>

namespace qoralis::core {

struct Version {
  std::uint16_t major = 0;
  std::uint16_t minor = 0;
  std::uint16_t patch = 0;

  [[nodiscard]] constexpr bool operator==(const Version&) const = default;
  [[nodiscard]] constexpr auto operator<=>(const Version&) const = default;
};

[[nodiscard]] std::string to_string(const Version& version);

// Architecture / library baseline version.
inline constexpr Version kVersion{0, 2, 0};

}  // namespace qoralis::core
