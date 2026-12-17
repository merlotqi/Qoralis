#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>

#include "qoralis/model/attribute.hpp"
#include "qoralis/model/grid.hpp"
#include "qoralis/model/types.hpp"
#include "qoralis/npcf/format.hpp"

namespace qoralis::npcf {

struct WriteOptions {
  std::uint32_t blockPoints = 65536;
  std::uint32_t sortMemoryMiB = 128;
  bool compress = true;
  bool overwrite = false;
};

// Writes one generic point cloud to an NPCF container.
//
// append() accepts positions in the dataset's integer grid and attribute
// values in the compact row layout (schema order, components contiguous,
// little-endian scalars). Point IDs are assigned as zero-based append order.
class Writer {
 public:
  Writer(const std::filesystem::path& output, model::GridEncoding grid, model::AttributeSchema schema,
         WriteOptions options = {});
  ~Writer();

  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;

  [[nodiscard]] model::PointId append(const model::Position3i& position,
                                      std::span<const std::byte> attributes);

  // Finalizes the container, validates it, and publishes the output file.
  [[nodiscard]] Metadata finish();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace qoralis::npcf
