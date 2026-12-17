#include "checksum.hpp"

#include <cstring>

namespace qoralis::npcf::detail {
namespace {
constexpr std::uint32_t prime1 = 2654435761U;
constexpr std::uint32_t prime2 = 2246822519U;
constexpr std::uint32_t prime3 = 3266489917U;
constexpr std::uint32_t prime4 = 668265263U;
constexpr std::uint32_t prime5 = 374761393U;

std::uint32_t read_u32(const unsigned char* data) noexcept {
  return static_cast<std::uint32_t>(data[0]) | (static_cast<std::uint32_t>(data[1]) << 8) |
         (static_cast<std::uint32_t>(data[2]) << 16) | (static_cast<std::uint32_t>(data[3]) << 24);
}

std::uint32_t rotate_left(std::uint32_t value, int count) noexcept {
  return (value << count) | (value >> (32 - count));
}

std::uint32_t round(std::uint32_t accumulator, std::uint32_t input) noexcept {
  accumulator += input * prime2;
  accumulator = rotate_left(accumulator, 13);
  accumulator *= prime1;
  return accumulator;
}
}  // namespace

std::uint32_t checksum(const void* data, std::size_t size) noexcept {
  const auto* cursor = static_cast<const unsigned char*>(data);
  const auto* const end = cursor + size;
  std::uint32_t hash;
  if (size >= 16) {
    const auto* const limit = end - 16;
    std::uint32_t v1 = prime1 + prime2;
    std::uint32_t v2 = prime2;
    std::uint32_t v3 = 0;
    std::uint32_t v4 = 0 - prime1;
    do {
      v1 = round(v1, read_u32(cursor));
      cursor += 4;
      v2 = round(v2, read_u32(cursor));
      cursor += 4;
      v3 = round(v3, read_u32(cursor));
      cursor += 4;
      v4 = round(v4, read_u32(cursor));
      cursor += 4;
    } while (cursor <= limit);
    hash = rotate_left(v1, 1) + rotate_left(v2, 7) + rotate_left(v3, 12) + rotate_left(v4, 18);
  } else {
    hash = prime5;
  }
  hash += static_cast<std::uint32_t>(size);
  while (cursor + 4 <= end) {
    hash += read_u32(cursor) * prime3;
    hash = rotate_left(hash, 17) * prime4;
    cursor += 4;
  }
  while (cursor < end) {
    hash += static_cast<std::uint32_t>(*cursor) * prime5;
    hash = rotate_left(hash, 11) * prime1;
    ++cursor;
  }
  hash ^= hash >> 15;
  hash *= prime2;
  hash ^= hash >> 13;
  hash *= prime3;
  hash ^= hash >> 16;
  return hash;
}

}  // namespace qoralis::npcf::detail
