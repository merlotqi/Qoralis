#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>

namespace qoralis::npcf::detail {

inline void put_u8(std::byte* dst, std::uint8_t value) noexcept { dst[0] = static_cast<std::byte>(value); }

inline void put_u16(std::byte* dst, std::uint16_t value) noexcept {
  dst[0] = static_cast<std::byte>(value & 0xff);
  dst[1] = static_cast<std::byte>((value >> 8) & 0xff);
}

inline void put_u32(std::byte* dst, std::uint32_t value) noexcept {
  for (int i = 0; i < 4; ++i) dst[i] = static_cast<std::byte>((value >> (8 * i)) & 0xff);
}

inline void put_u64(std::byte* dst, std::uint64_t value) noexcept {
  for (int i = 0; i < 8; ++i) dst[i] = static_cast<std::byte>((value >> (8 * i)) & 0xff);
}

inline void put_i32(std::byte* dst, std::int32_t value) noexcept {
  put_u32(dst, static_cast<std::uint32_t>(value));
}

inline void put_f64(std::byte* dst, double value) noexcept {
  put_u64(dst, std::bit_cast<std::uint64_t>(value));
}

inline std::uint8_t get_u8(const std::byte* src) noexcept { return std::to_integer<std::uint8_t>(src[0]); }

inline std::uint16_t get_u16(const std::byte* src) noexcept {
  return static_cast<std::uint16_t>(get_u8(src)) |
         static_cast<std::uint16_t>(static_cast<std::uint16_t>(get_u8(src + 1)) << 8);
}

inline std::uint32_t get_u32(const std::byte* src) noexcept {
  return static_cast<std::uint32_t>(get_u8(src)) |
         (static_cast<std::uint32_t>(get_u8(src + 1)) << 8) |
         (static_cast<std::uint32_t>(get_u8(src + 2)) << 16) |
         (static_cast<std::uint32_t>(get_u8(src + 3)) << 24);
}

inline std::uint64_t get_u64(const std::byte* src) noexcept {
  std::uint64_t value = 0;
  for (int i = 0; i < 8; ++i) value |= static_cast<std::uint64_t>(get_u8(src + i)) << (8 * i);
  return value;
}

inline std::int32_t get_i32(const std::byte* src) noexcept { return static_cast<std::int32_t>(get_u32(src)); }

inline double get_f64(const std::byte* src) noexcept {
  return std::bit_cast<double>(get_u64(src));
}

}  // namespace qoralis::npcf::detail
