#pragma once

#include <cstddef>
#include <cstdint>
#include <condition_variable>
#include <exception>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "qoralis/memory/ref_ptr.hpp"
#include "qoralis/npcf/dataset.hpp"
#include "qoralis/runtime/memory_manager.hpp"
#include "qoralis/runtime/resident_block.hpp"

namespace qoralis::runtime {

struct BlockCacheStats {
  std::uint64_t hits = 0;
  std::uint64_t misses = 0;
  std::uint64_t loads = 0;
  std::uint64_t evictions = 0;
  std::uint64_t residentBlocks = 0;
  std::uint64_t residentBytes = 0;
};

// Bounded, thread-safe LRU cache of decoded NPCF blocks.
//
// The cache holds one reference per resident block. Callers receive their own
// ref_ptr; a block referenced outside the cache is pinned and is never chosen
// for eviction, even if this causes a load to fail with MemoryBudgetExceeded.
// Callers that drop all references allow the memory to be reclaimed when the
// cache evicts the entry.
class BlockCache {
 public:
  explicit BlockCache(npcf::Dataset dataset, std::shared_ptr<MemoryManager> memory = {});

  BlockCache(const BlockCache&) = delete;
  BlockCache& operator=(const BlockCache&) = delete;

  // Returns the cached/decoded block or throws on I/O, validation, or budget
  // errors.
  [[nodiscard]] memory::ref_ptr<ResidentBlock> get(std::uint64_t block_id);

  // Loads a block into the cache and releases the caller's reference.
  void prefetch(std::uint64_t block_id);

  [[nodiscard]] bool contains(std::uint64_t block_id) const;
  [[nodiscard]] bool evict(std::uint64_t block_id);
  void clear();

  [[nodiscard]] const npcf::Dataset& dataset() const noexcept { return dataset_; }
  [[nodiscard]] std::shared_ptr<MemoryManager> memory_manager() const noexcept { return memory_; }

  [[nodiscard]] BlockCacheStats stats() const;
  [[nodiscard]] std::size_t resident_count() const;
  [[nodiscard]] std::size_t resident_bytes() const;

 private:
  struct Entry {
    std::uint64_t id;
    memory::ref_ptr<ResidentBlock> block;
  };

  struct LoadingState {
    std::mutex mutex;
    std::condition_variable condition;
    bool done = false;
    memory::ref_ptr<ResidentBlock> block;
    std::exception_ptr error;
  };

  mutable std::mutex mutex_;
  npcf::Dataset dataset_;
  std::shared_ptr<MemoryManager> memory_;
  std::list<Entry> lru_;
  std::unordered_map<std::uint64_t, std::list<Entry>::iterator> entries_;
  std::unordered_map<std::uint64_t, std::shared_ptr<LoadingState>> loading_;
  std::uint64_t resident_bytes_ = 0;
  BlockCacheStats stats_;
};

}  // namespace qoralis::runtime
