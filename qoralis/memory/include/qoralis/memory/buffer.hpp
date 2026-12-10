#pragma once

#include <cstddef>
namespace qoralis::memory {

class Buffer {
 public:
  explicit Buffer();
  ~Buffer();

  Buffer(const Buffer&) = delete;
  Buffer& operator=(const Buffer&) = delete;

  Buffer(Buffer&&) noexcept;
  Buffer& operator=(Buffer&&) noexcept;

  std::size_t size() const noexcept;
  std::size_t capacity() const noexcept;

  bool empty() const noexcept;
};

}  // namespace qoralis::memory
