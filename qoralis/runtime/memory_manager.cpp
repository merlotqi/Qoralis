#include "qoralis/runtime/memory_manager.hpp"

#include <limits>
#include <string>

#include "qoralis/core/status.hpp"

namespace qoralis::runtime {
namespace {
constexpr std::size_t index_of(MemoryCategory category) noexcept {
  return static_cast<std::size_t>(category);
}

std::size_t saturating_add(std::size_t a, std::size_t b) noexcept {
  const auto max = std::numeric_limits<std::size_t>::max();
  if (a > max - b) return max;
  return a + b;
}
}  // namespace

std::string_view memory_category_name(MemoryCategory category) noexcept {
  switch (category) {
    case MemoryCategory::Metadata:
      return "Metadata";
    case MemoryCategory::IndexPages:
      return "IndexPages";
    case MemoryCategory::DecodedBlocks:
      return "DecodedBlocks";
    case MemoryCategory::IoStaging:
      return "IoStaging";
    case MemoryCategory::ComputeWorkingSet:
      return "ComputeWorkingSet";
    case MemoryCategory::TransferBuffers:
      return "TransferBuffers";
    case MemoryCategory::RuntimeOverhead:
      return "RuntimeOverhead";
    case MemoryCategory::Count:
      break;
  }
  return "Unknown";
}

MemoryBudgetExceeded::MemoryBudgetExceeded(MemoryCategory category, std::size_t requested, std::size_t limit,
                                           std::size_t used)
    : core::Error(core::ErrorCode::OutOfMemory,
                  "Memory budget exceeded for " + std::string(memory_category_name(category)) +
                      ": requested " + std::to_string(requested) + " bytes, used " + std::to_string(used) +
                      ", limit " + std::to_string(limit)),
      category_(category),
      requested_(requested),
      limit_(limit),
      used_(used) {}

MemoryManager::MemoryManager() {
  limits_.fill(std::numeric_limits<Size>::max());
}

MemoryManager::MemoryManager(const std::array<Size, kMemoryCategoryCount>& limits) : limits_(limits) {}

void MemoryManager::set_limit(MemoryCategory category, Size bytes) {
  const std::lock_guard lock(mutex_);
  const auto index = index_of(category);
  if (bytes < used_[index])
    throw core::Error(core::ErrorCode::InvalidArgument,
                      "Memory limit cannot be lower than currently used bytes");
  limits_[index] = bytes;
}

MemoryManager::Size MemoryManager::limit(MemoryCategory category) const {
  const std::lock_guard lock(mutex_);
  return limits_[index_of(category)];
}

MemoryManager::Size MemoryManager::used(MemoryCategory category) const {
  const std::lock_guard lock(mutex_);
  return used_[index_of(category)];
}

MemoryManager::Size MemoryManager::peak(MemoryCategory category) const {
  const std::lock_guard lock(mutex_);
  return peak_[index_of(category)];
}

MemoryManager::Size MemoryManager::total_used() const {
  const std::lock_guard lock(mutex_);
  Size total = 0;
  for (const auto value : used_) total = saturating_add(total, value);
  return total;
}

MemoryManager::Size MemoryManager::total_limit() const {
  const std::lock_guard lock(mutex_);
  Size total = 0;
  for (const auto value : limits_) total = saturating_add(total, value);
  return total;
}

bool MemoryManager::can_fit(MemoryCategory category, Size bytes) const {
  const std::lock_guard lock(mutex_);
  const auto index = index_of(category);
  return bytes <= limits_[index] && used_[index] <= limits_[index] - bytes;
}

bool MemoryManager::try_reserve(MemoryCategory category, Size bytes) {
  const std::lock_guard lock(mutex_);
  const auto index = index_of(category);
  if (bytes > limits_[index] || used_[index] > limits_[index] - bytes) return false;
  used_[index] += bytes;
  if (used_[index] > peak_[index]) peak_[index] = used_[index];
  return true;
}

void MemoryManager::reserve(MemoryCategory category, Size bytes) {
  const std::lock_guard lock(mutex_);
  const auto index = index_of(category);
  if (bytes > limits_[index] || used_[index] > limits_[index] - bytes)
    throw MemoryBudgetExceeded(category, bytes, limits_[index], used_[index]);
  used_[index] += bytes;
  if (used_[index] > peak_[index]) peak_[index] = used_[index];
}

void MemoryManager::release(MemoryCategory category, Size bytes) noexcept {
  const std::lock_guard lock(mutex_);
  const auto index = index_of(category);
  used_[index] = bytes <= used_[index] ? used_[index] - bytes : 0;
}

MemoryUsage MemoryManager::snapshot() const {
  const std::lock_guard lock(mutex_);
  return {used_, peak_, limits_};
}

}  // namespace qoralis::runtime
