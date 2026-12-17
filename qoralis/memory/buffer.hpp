#pragma once

#include <cstddef>
#include <span>

#include "qoralis/memory/allocator.hpp"
#include "qoralis/memory/buffer_view.hpp"

namespace qoralis::memory {

// Owns a contiguous, aligned byte buffer. Buffer is move-only; copying is
// disabled because ownership must remain explicit.
//
// Memory is allocated and freed through the same Allocator. The allocator must
// outlive the buffer.
class Buffer {
 public:
  Buffer() noexcept;
  explicit Buffer(std::size_t size, std::size_t alignment = alignof(std::max_align_t),
                  Allocator* allocator = nullptr);
  ~Buffer();

  Buffer(const Buffer&) = delete;
  Buffer& operator=(const Buffer&) = delete;

  Buffer(Buffer&& other) noexcept;
  Buffer& operator=(Buffer&& other) noexcept;

  void swap(Buffer& other) noexcept;

  [[nodiscard]] std::size_t size() const noexcept { return size_; }
  [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
  [[nodiscard]] std::size_t alignment() const noexcept { return alignment_; }
  [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

  [[nodiscard]] std::byte* data() noexcept { return data_; }
  [[nodiscard]] const std::byte* data() const noexcept { return data_; }
  [[nodiscard]] std::span<std::byte> bytes() noexcept { return {data_, size_}; }
  [[nodiscard]] std::span<const std::byte> bytes() const noexcept { return {data_, size_}; }

  [[nodiscard]] BufferView view() noexcept { return {data_, size_}; }
  [[nodiscard]] ConstBufferView view() const noexcept { return {data_, size_}; }

  // Changes the visible byte count. Growing preserves old bytes and
  // zero-initializes newly exposed bytes.
  void resize(std::size_t size);

  // Ensures capacity for at least new_capacity bytes, preserving current bytes.
  void reserve(std::size_t new_capacity);

  // Sets the visible size to zero while retaining allocated capacity.
  void clear() noexcept { size_ = 0; }

  // Creates an owned copy of the visible bytes using the same allocator.
  [[nodiscard]] Buffer clone() const;

  // Releases all allocated memory.
  void reset() noexcept;

 private:
  Allocator* allocator_ = nullptr;
  std::byte* data_ = nullptr;
  std::size_t size_ = 0;
  std::size_t capacity_ = 0;
  std::size_t alignment_ = alignof(std::max_align_t);
};

void swap(Buffer& a, Buffer& b) noexcept;

}  // namespace qoralis::memory
