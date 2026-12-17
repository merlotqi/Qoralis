#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>

#include "format_internal.hpp"

namespace qoralis::npcf::detail {

// Memory-bounded external Morton sorter for fixed-size point rows.
class Sorter {
 public:
  Sorter(const std::filesystem::path& directory, std::size_t stride, std::uint32_t memoryMiB);
  ~Sorter();

  Sorter(const Sorter&) = delete;
  Sorter& operator=(const Sorter&) = delete;

  void add(std::span<const std::byte> row, const model::Position3i& position);
  void drain(const std::function<void(const std::byte*)>& emit);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace qoralis::npcf::detail
