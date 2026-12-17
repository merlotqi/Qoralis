#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "qoralis/model/attribute.hpp"
#include "qoralis/model/block.hpp"
#include "qoralis/npcf/format.hpp"

namespace qoralis::npcf {

// Read-only handle to an NPCF file. Copyable and safe to share between threads
// for concurrent reads.
class Dataset {
 public:
  static Dataset open(const std::filesystem::path& path);

  [[nodiscard]] const Metadata& metadata() const;
  [[nodiscard]] std::uint64_t bytesRead() const;

  [[nodiscard]] std::optional<NodeInfo> root() const;
  [[nodiscard]] NodeInfo node(NodeId id) const;

  [[nodiscard]] std::vector<DisplaySample> readDisplay(NodeId id) const;
  [[nodiscard]] std::vector<model::PointId> displayIds(NodeId id) const;

  [[nodiscard]] model::PointBlock readBlock(std::uint64_t block) const;
  // Projects only the requested attribute columns. IDs and positions are
  // always decoded; attributes are returned in the requested order.
  [[nodiscard]] BlockData readBlock(std::uint64_t block,
                                    std::span<const std::size_t> attribute_indices) const;
  [[nodiscard]] model::AttributeColumn readColumn(std::uint64_t block, std::size_t attribute_index) const;

  [[nodiscard]] Location locate(model::PointId id) const;
  [[nodiscard]] PointRecord readPoint(model::PointId id) const;

  // Full integrity and consistency verification.
  void verify() const;

 private:
  struct Impl;
  explicit Dataset(std::shared_ptr<Impl> impl);
  std::shared_ptr<Impl> impl_;
};

}  // namespace qoralis::npcf
