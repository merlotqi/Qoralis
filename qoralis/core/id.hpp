#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <type_traits>

namespace qoralis::core {

// Strongly typed identifier. Zero is reserved as the invalid/unset value.
template <typename Tag, typename Underlying = std::uint64_t>
class Id {
  static_assert(std::is_integral_v<Underlying>, "Id underlying type must be integral");

 public:
  using tag_type = Tag;
  using value_type = Underlying;

  constexpr Id() noexcept = default;
  explicit constexpr Id(Underlying value) noexcept : value_(value) {}

  [[nodiscard]] constexpr Underlying value() const noexcept { return value_; }
  [[nodiscard]] constexpr bool valid() const noexcept { return value_ != 0; }
  [[nodiscard]] constexpr explicit operator bool() const noexcept { return valid(); }

  [[nodiscard]] constexpr bool operator==(const Id&) const = default;
  [[nodiscard]] constexpr auto operator<=>(const Id&) const = default;

 private:
  Underlying value_{0};
};

// Allocates monotonically increasing IDs starting at 1. Not thread-safe; each
// owner/thread must synchronize access or use its own generator.
template <typename Tag, typename Underlying = std::uint64_t>
class IdGenerator {
 public:
  using IdType = Id<Tag, Underlying>;

  [[nodiscard]] constexpr IdType next() noexcept { return IdType(++next_); }
  [[nodiscard]] constexpr IdType current() const noexcept { return IdType(next_); }
  constexpr void reset() noexcept { next_ = 0; }

 private:
  Underlying next_ = 0;
};

}  // namespace qoralis::core

namespace std {

template <typename Tag, typename Underlying>
struct hash<qoralis::core::Id<Tag, Underlying>> {
  [[nodiscard]] std::size_t operator()(const qoralis::core::Id<Tag, Underlying>& id) const noexcept {
    return std::hash<Underlying>{}(id.value());
  }
};

}  // namespace std
