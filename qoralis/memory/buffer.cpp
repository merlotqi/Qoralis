#include "qoralis/memory/buffer.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

#include "qoralis/core/status.hpp"

namespace qoralis::memory {
namespace {
void validate_alignment(std::size_t alignment) {
  if (alignment == 0 || (alignment & (alignment - 1)) != 0)
    throw core::Error(core::ErrorCode::InvalidArgument, "Buffer alignment must be a power of two");
}
}  // namespace

Buffer::Buffer() noexcept : allocator_(&default_allocator()) {}

Buffer::Buffer(std::size_t size, std::size_t alignment, Allocator* allocator)
    : allocator_(allocator ? allocator : &default_allocator()), alignment_(alignment) {
  validate_alignment(alignment_);
  if (size == 0) return;
  data_ = static_cast<std::byte*>(allocator_->allocate(size, alignment_));
  capacity_ = size;
  size_ = size;
  std::memset(data_, 0, size_);
}

Buffer::~Buffer() { reset(); }

Buffer::Buffer(Buffer&& other) noexcept
    : allocator_(other.allocator_),
      data_(other.data_),
      size_(other.size_),
      capacity_(other.capacity_),
      alignment_(other.alignment_) {
  other.data_ = nullptr;
  other.size_ = 0;
  other.capacity_ = 0;
}

Buffer& Buffer::operator=(Buffer&& other) noexcept {
  if (this != &other) {
    reset();
    allocator_ = other.allocator_;
    data_ = other.data_;
    size_ = other.size_;
    capacity_ = other.capacity_;
    alignment_ = other.alignment_;
    other.data_ = nullptr;
    other.size_ = 0;
    other.capacity_ = 0;
  }
  return *this;
}

void Buffer::swap(Buffer& other) noexcept {
  std::swap(allocator_, other.allocator_);
  std::swap(data_, other.data_);
  std::swap(size_, other.size_);
  std::swap(capacity_, other.capacity_);
  std::swap(alignment_, other.alignment_);
}

void Buffer::resize(std::size_t size) {
  if (size > capacity_) {
    const auto max = std::numeric_limits<std::size_t>::max();
    std::size_t grown = capacity_ == 0 ? 1 : capacity_;
    while (grown < size) {
      if (grown > max / 2) {
        grown = size;
        break;
      }
      grown *= 2;
    }
    reserve(grown);
  }
  if (size > size_ && data_) std::memset(data_ + size_, 0, size - size_);
  size_ = size;
}

void Buffer::reserve(std::size_t new_capacity) {
  if (new_capacity <= capacity_) return;
  if (new_capacity == 0) return;
  void* memory = allocator_->allocate(new_capacity, alignment_);
  if (size_ != 0) std::memcpy(memory, data_, size_);
  if (data_) allocator_->deallocate(data_, capacity_, alignment_);
  data_ = static_cast<std::byte*>(memory);
  capacity_ = new_capacity;
}

Buffer Buffer::clone() const {
  Buffer copy(size_, alignment_, allocator_);
  if (size_ != 0) std::memcpy(copy.data_, data_, size_);
  return copy;
}

void Buffer::reset() noexcept {
  if (data_) {
    allocator_->deallocate(data_, capacity_, alignment_);
    data_ = nullptr;
  }
  size_ = 0;
  capacity_ = 0;
}

void swap(Buffer& a, Buffer& b) noexcept { a.swap(b); }

}  // namespace qoralis::memory
