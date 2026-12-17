#pragma once

#include <array>
#include <cstddef>
#include <mutex>
#include <string_view>

#include "qoralis/core/status.hpp"

namespace qoralis::runtime {

enum class MemoryCategory : std::size_t {
  Metadata = 0,
  IndexPages,
  DecodedBlocks,
  IoStaging,
  ComputeWorkingSet,
  TransferBuffers,
  RuntimeOverhead,
  Count,
};

inline constexpr std::size_t kMemoryCategoryCount = static_cast<std::size_t>(MemoryCategory::Count);

[[nodiscard]] std::string_view memory_category_name(MemoryCategory category) noexcept;

struct MemoryUsage {
  std::array<std::size_t, kMemoryCategoryCount> current{};
  std::array<std::size_t, kMemoryCategoryCount> peak{};
  std::array<std::size_t, kMemoryCategoryCount> limit{};
};

class MemoryBudgetExceeded : public core::Error {
 public:
  MemoryBudgetExceeded(MemoryCategory category, std::size_t requested, std::size_t limit, std::size_t used);

  [[nodiscard]] MemoryCategory category() const noexcept { return category_; }
  [[nodiscard]] std::size_t requested() const noexcept { return requested_; }
  [[nodiscard]] std::size_t limit() const noexcept { return limit_; }
  [[nodiscard]] std::size_t used() const noexcept { return used_; }

 private:
  MemoryCategory category_;
  std::size_t requested_;
  std::size_t limit_;
  std::size_t used_;
};

// Explicit budgeting for runtime memory categories. The default constructor
// creates unlimited categories; set limits before loading data.
class MemoryManager {
 public:
  using Size = std::size_t;

  MemoryManager();
  explicit MemoryManager(const std::array<Size, kMemoryCategoryCount>& limits);

  // Fails if the new limit is below the amount already reserved.
  void set_limit(MemoryCategory category, Size bytes);
  [[nodiscard]] Size limit(MemoryCategory category) const;
  [[nodiscard]] Size used(MemoryCategory category) const;
  [[nodiscard]] Size peak(MemoryCategory category) const;
  [[nodiscard]] Size total_used() const;
  [[nodiscard]] Size total_limit() const;

  [[nodiscard]] bool can_fit(MemoryCategory category, Size bytes) const;
  [[nodiscard]] bool try_reserve(MemoryCategory category, Size bytes);
  void reserve(MemoryCategory category, Size bytes);
  void release(MemoryCategory category, Size bytes) noexcept;

  [[nodiscard]] MemoryUsage snapshot() const;

 private:
  mutable std::mutex mutex_;
  std::array<Size, kMemoryCategoryCount> limits_{};
  std::array<Size, kMemoryCategoryCount> used_{};
  std::array<Size, kMemoryCategoryCount> peak_{};
};

}  // namespace qoralis::runtime
