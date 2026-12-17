#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace qoralis::npcf::detail {

// XXH32 with seed 0, used for all NPCF integrity fields.
[[nodiscard]] std::uint32_t checksum(const void* data, std::size_t size) noexcept;
[[nodiscard]] inline std::uint32_t checksum(std::span<const std::byte> data) noexcept {
  return checksum(data.data(), data.size());
}

}  // namespace qoralis::npcf::detail
