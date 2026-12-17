#include "qoralis/runtime/resident_block.hpp"

#include <utility>

namespace qoralis::runtime {

std::size_t decoded_block_bytes(const model::PointBlock& block) noexcept {
  std::size_t bytes = block.ids().size() * sizeof(model::PointId);
  bytes += block.positions().size() * 3 * sizeof(std::int32_t);
  for (const auto& attribute : block.attributes()) bytes += attribute.byte_size();
  return bytes;
}

ResidentBlock::ResidentBlock(std::shared_ptr<MemoryManager> memory, std::uint64_t block_id,
                             model::PointBlock block)
    : memory_(std::move(memory)),
      block_id_(block_id),
      block_(std::move(block)),
      bytes_(decoded_block_bytes(block_)) {
  if (memory_) memory_->reserve(MemoryCategory::DecodedBlocks, bytes_);
}

ResidentBlock::~ResidentBlock() {
  if (memory_) memory_->release(MemoryCategory::DecodedBlocks, bytes_);
}

}  // namespace qoralis::runtime
