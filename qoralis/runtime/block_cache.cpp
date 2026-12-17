#include "qoralis/runtime/block_cache.hpp"

#include <exception>
#include <stdexcept>
#include <utility>

namespace qoralis::runtime {

BlockCache::BlockCache(npcf::Dataset dataset, std::shared_ptr<MemoryManager> memory)
    : dataset_(std::move(dataset)), memory_(memory ? std::move(memory) : std::make_shared<MemoryManager>()) {}

memory::ref_ptr<ResidentBlock> BlockCache::get(std::uint64_t block_id) {
  std::shared_ptr<LoadingState> state;
  bool loader = false;
  {
    const std::lock_guard lock(mutex_);
    if (const auto found = entries_.find(block_id); found != entries_.end()) {
      ++stats_.hits;
      lru_.splice(lru_.begin(), lru_, found->second);
      return found->second->block;
    }
    ++stats_.misses;
    if (const auto pending = loading_.find(block_id); pending != loading_.end()) {
      state = pending->second;
    } else {
      state = std::make_shared<LoadingState>();
      loading_.emplace(block_id, state);
      loader = true;
    }
  }

  if (!loader) {
    std::unique_lock state_lock(state->mutex);
    state->condition.wait(state_lock, [&state] { return state->done; });
    if (state->error) std::rethrow_exception(state->error);
    return state->block;
  }

  memory::ref_ptr<ResidentBlock> resident;
  std::exception_ptr error;
  try {
    model::PointBlock loaded = dataset_.readBlock(block_id);
    const auto bytes = decoded_block_bytes(loaded);
    const std::lock_guard lock(mutex_);
    while (!memory_->can_fit(MemoryCategory::DecodedBlocks, bytes)) {
      auto victim = lru_.end();
      for (auto it = lru_.end(); it != lru_.begin();) {
        --it;
        if (it->block.use_count() <= 1) {
          victim = it;
          break;
        }
      }
      if (victim == lru_.end()) break;
      resident_bytes_ -= victim->block->byte_size();
      entries_.erase(victim->id);
      lru_.erase(victim);
      ++stats_.evictions;
    }
    resident = memory::ref_ptr<ResidentBlock>(new ResidentBlock(memory_, block_id, std::move(loaded)));
    ++stats_.loads;
    resident_bytes_ += resident->byte_size();
    lru_.push_front({block_id, resident});
    entries_.emplace(block_id, lru_.begin());
    loading_.erase(block_id);
  } catch (...) {
    error = std::current_exception();
    const std::lock_guard lock(mutex_);
    loading_.erase(block_id);
  }

  {
    const std::lock_guard state_lock(state->mutex);
    state->block = error ? memory::ref_ptr<ResidentBlock>{} : resident;
    state->error = error;
    state->done = true;
  }
  state->condition.notify_all();
  if (error) std::rethrow_exception(error);
  return resident;
}

void BlockCache::prefetch(std::uint64_t block_id) { (void)get(block_id); }

bool BlockCache::contains(std::uint64_t block_id) const {
  const std::lock_guard lock(mutex_);
  return entries_.contains(block_id);
}

bool BlockCache::evict(std::uint64_t block_id) {
  const std::lock_guard lock(mutex_);
  const auto found = entries_.find(block_id);
  if (found == entries_.end()) return false;
  resident_bytes_ -= found->second->block->byte_size();
  lru_.erase(found->second);
  entries_.erase(found);
  ++stats_.evictions;
  return true;
}

void BlockCache::clear() {
  const std::lock_guard lock(mutex_);
  stats_.evictions += lru_.size();
  entries_.clear();
  lru_.clear();
  resident_bytes_ = 0;
}

BlockCacheStats BlockCache::stats() const {
  const std::lock_guard lock(mutex_);
  BlockCacheStats result = stats_;
  result.residentBlocks = lru_.size();
  result.residentBytes = resident_bytes_;
  return result;
}

std::size_t BlockCache::resident_count() const {
  const std::lock_guard lock(mutex_);
  return lru_.size();
}

std::size_t BlockCache::resident_bytes() const {
  const std::lock_guard lock(mutex_);
  return resident_bytes_;
}

}  // namespace qoralis::runtime
