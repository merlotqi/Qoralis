#pragma once

#include <cstddef>

namespace qoralis::memory {

// Interface for aligned memory allocation.
//
// Implementations may wrap the platform allocator, mimalloc, jemalloc, or a
// dedicated allocator backend. A buffer must always be deallocated by the same
// allocator that allocated it.
class Allocator {
 public:
  Allocator() = default;
  virtual ~Allocator() = default;

  Allocator(const Allocator&) = delete;
  Allocator& operator=(const Allocator&) = delete;

  // bytes must be greater than zero; alignment must be a power of two.
  virtual void* allocate(std::size_t bytes, std::size_t alignment) = 0;

  // memory may be null. bytes and alignment must match the allocation call.
  virtual void deallocate(void* memory, std::size_t bytes, std::size_t alignment) noexcept = 0;
};

// Default allocator backed by the platform's aligned operator new/delete.
class SystemAllocator final : public Allocator {
 public:
  void* allocate(std::size_t bytes, std::size_t alignment) override;
  void deallocate(void* memory, std::size_t bytes, std::size_t alignment) noexcept override;
};

// Process-wide default allocator. The returned reference remains valid for the
// lifetime of the process.
[[nodiscard]] Allocator& default_allocator() noexcept;

}  // namespace qoralis::memory
