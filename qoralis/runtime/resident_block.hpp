#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

#include "qoralis/memory/ref_ptr.hpp"
#include "qoralis/model/block.hpp"
#include "qoralis/runtime/memory_manager.hpp"

namespace qoralis::runtime {

// Logical decoded size of a point block for memory accounting.
[[nodiscard]] std::size_t decoded_block_bytes(const model::PointBlock& block) noexcept;

// A decoded, immutable point block with reference-counted lifetime and
// automatic memory-budget accounting.
class ResidentBlock final : public memory::RefCounted {
 public:
  ResidentBlock(std::shared_ptr<MemoryManager> memory, std::uint64_t block_id, model::PointBlock block);
  ~ResidentBlock() override;

  [[nodiscard]] std::uint64_t block_id() const noexcept { return block_id_; }
  [[nodiscard]] const model::PointBlock& block() const noexcept { return block_; }
  [[nodiscard]] std::size_t byte_size() const noexcept { return bytes_; }

 private:
  std::shared_ptr<MemoryManager> memory_;
  std::uint64_t block_id_;
  model::PointBlock block_;
  std::size_t bytes_;
};

}  // namespace qoralis::runtime
