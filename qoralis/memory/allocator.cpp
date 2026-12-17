#include "qoralis/memory/allocator.hpp"

#include <cstddef>
#include <new>

#include "qoralis/core/status.hpp"

namespace qoralis::memory {
namespace {
bool valid_alignment(std::size_t alignment) noexcept {
  return alignment != 0 && (alignment & (alignment - 1)) == 0;
}
}  // namespace

void* SystemAllocator::allocate(std::size_t bytes, std::size_t alignment) {
  if (bytes == 0) throw core::Error(core::ErrorCode::InvalidArgument, "Allocation size must be greater than zero");
  if (!valid_alignment(alignment))
    throw core::Error(core::ErrorCode::InvalidArgument, "Alignment must be a power of two");
  if (alignment <= alignof(std::max_align_t)) return ::operator new(bytes);
  return ::operator new(bytes, std::align_val_t(alignment));
}

void SystemAllocator::deallocate(void* memory, std::size_t bytes, std::size_t alignment) noexcept {
  if (!memory) return;
  if (alignment <= alignof(std::max_align_t)) {
    ::operator delete(memory);
  } else {
    ::operator delete(memory, std::align_val_t(alignment));
  }
  (void)bytes;
}

Allocator& default_allocator() noexcept {
  static SystemAllocator allocator;
  return allocator;
}

}  // namespace qoralis::memory
