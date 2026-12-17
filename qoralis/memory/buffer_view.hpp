#pragma once

#include <cstddef>
#include <span>

namespace qoralis::memory {

// Non-owning mutable view of bytes.
class BufferView {
 public:
  constexpr BufferView() noexcept = default;
  constexpr BufferView(std::byte* data, std::size_t size) noexcept : data_(data), size_(size) {}
  constexpr BufferView(std::span<std::byte> bytes) noexcept : data_(bytes.data()), size_(bytes.size()) {}

  [[nodiscard]] constexpr std::byte* data() const noexcept { return data_; }
  [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }
  [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }
  [[nodiscard]] constexpr std::span<std::byte> bytes() const noexcept { return {data_, size_}; }
  [[nodiscard]] explicit constexpr operator bool() const noexcept { return data_ != nullptr; }

 private:
  std::byte* data_ = nullptr;
  std::size_t size_ = 0;
};

// Non-owning read-only view of bytes.
class ConstBufferView {
 public:
  constexpr ConstBufferView() noexcept = default;
  constexpr ConstBufferView(const std::byte* data, std::size_t size) noexcept : data_(data), size_(size) {}
  constexpr ConstBufferView(std::span<const std::byte> bytes) noexcept : data_(bytes.data()), size_(bytes.size()) {}

  [[nodiscard]] constexpr const std::byte* data() const noexcept { return data_; }
  [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }
  [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }
  [[nodiscard]] constexpr std::span<const std::byte> bytes() const noexcept { return {data_, size_}; }
  [[nodiscard]] explicit constexpr operator bool() const noexcept { return data_ != nullptr; }

 private:
  const std::byte* data_ = nullptr;
  std::size_t size_ = 0;
};

}  // namespace qoralis::memory
