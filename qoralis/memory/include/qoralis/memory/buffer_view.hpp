#pragma once

#include <cstddef>
namespace qoralis::memory {

struct BufferView {
  void* data;
  std::size_t size;
};

}  // namespace qoralis::memory
