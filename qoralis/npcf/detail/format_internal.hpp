#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "binary.hpp"
#include "checksum.hpp"
#include "qoralis/core/status.hpp"
#include "qoralis/model/attribute.hpp"
#include "qoralis/model/block.hpp"
#include "qoralis/model/grid.hpp"
#include "qoralis/npcf/format.hpp"

namespace qoralis::npcf::detail {

inline constexpr std::size_t kPreviewEntryBytes = kDisplaySampleBytes + sizeof(model::PointId);
inline constexpr std::uint32_t kMaxBlockPoints = 262144;
inline constexpr std::uint64_t kMaxPoints = std::uint64_t{1} << 46;
inline constexpr std::size_t kMaxSchemaBytes = 16 * 1024 * 1024;
inline constexpr std::uint64_t kMaxBlockBytes = 64ULL * 1024 * 1024;

inline constexpr std::uint16_t kColumnPointId = 0;
inline constexpr std::uint16_t kColumnPositionX = 1;
inline constexpr std::uint16_t kColumnPositionY = 2;
inline constexpr std::uint16_t kColumnPositionZ = 3;
inline constexpr std::uint16_t kColumnAttributeBase = 4;
inline constexpr std::uint8_t kCodecRaw = 0;
inline constexpr std::uint8_t kCodecLz4 = 1;

// Internal sorter row layout (native values; serialization is explicit).
inline constexpr std::size_t kRowIdOffset = 0;
inline constexpr std::size_t kRowPositionOffset = 8;
inline constexpr std::size_t kRowAttributesOffset = 20;

inline void require(bool condition, const char* message,
                    core::ErrorCode code = core::ErrorCode::InvalidArgument) {
  if (!condition) throw core::Error(code, message);
}

inline void require_corrupt(bool condition, const char* message) {
  require(condition, message, core::ErrorCode::CorruptedData);
}

inline void require_io(bool condition, const char* message) {
  require(condition, message, core::ErrorCode::IoError);
}

inline void require_unsupported(bool condition, const char* message) {
  require(condition, message, core::ErrorCode::Unsupported);
}

struct Header {
  model::GridEncoding grid;
  std::array<std::byte, 16> uuid{};
  std::uint64_t fileBytes = 0;
  std::uint64_t pointCount = 0;
  std::uint64_t blockCount = 0;
  std::uint64_t nodeCount = 0;
  std::uint32_t blockPoints = 0;
  std::uint32_t flags = 0;
  std::uint64_t schemaOffset = 0;
  std::uint32_t schemaBytes = 0;
  std::uint32_t schemaHash = 0;
  std::uint64_t rootOffset = 0;
  std::uint64_t rootPreviewOffset = 0;
  std::uint64_t directoryOffset = 0;
  std::uint64_t dataOffset = 0;
  std::uint64_t idIndexOffset = 0;
  std::uint64_t extensionsOffset = 0;
  std::uint64_t extensionsBytes = 0;
  model::Position3i lo{};
  model::Position3i hi{};
  std::uint8_t previewColorShift = 0;
};

struct DiskNode {
  std::uint64_t firstRow = 0;
  std::uint64_t count = 0;
  std::uint64_t firstChild = 0;
  std::uint64_t offset = 0;
  model::Position3i lo{};
  model::Position3i hi{};
  std::uint32_t displayCount = 0;
  std::uint32_t payloadHash = 0;
  std::uint32_t idHash = 0;
  std::uint8_t level = 0;
  std::uint8_t childCount = 0;
};

struct DiskColumn {
  std::uint64_t offset = 0;
  std::uint32_t stored = 0;
  std::uint32_t raw = 0;
  std::uint32_t hash = 0;
  std::uint16_t field = 0;
  std::uint8_t codec = 0;
};

struct Level {
  std::uint64_t first = 0;
  std::uint64_t count = 0;
  std::uint64_t span = 0;
};

using Tree = std::vector<Level>;

inline constexpr std::uint64_t ceil_div(std::uint64_t value, std::uint64_t divisor) {
  return value / divisor + (value % divisor == 0 ? 0 : 1);
}

[[nodiscard]] inline std::uint64_t index_page_bytes() noexcept {
  return static_cast<std::uint64_t>(kIndexPagePoints) * sizeof(model::PointId) + sizeof(std::uint32_t);
}

[[nodiscard]] inline std::uint64_t index_bytes(std::uint64_t pointCount) noexcept {
  return pointCount * sizeof(model::PointId) +
         ceil_div(pointCount, kIndexPagePoints) * sizeof(std::uint32_t);
}

[[nodiscard]] inline std::uint64_t node_offset(const Header& header, NodeId id) noexcept {
  return id + 1 == header.nodeCount ? header.rootOffset : header.directoryOffset + id * kNodeBytes;
}

void validate_grid(const model::GridEncoding& grid);
void validate_schema_for_npcf(const model::AttributeSchema& schema);
void validate_block_points(std::uint32_t blockPoints, const model::AttributeSchema& schema);

[[nodiscard]] std::vector<std::byte> serialize_schema(const model::AttributeSchema& schema);
[[nodiscard]] model::AttributeSchema parse_schema(std::span<const std::byte> bytes);

[[nodiscard]] std::array<std::byte, kHeaderBytes> serialize_header(const Header& header);
[[nodiscard]] Header parse_header(std::span<const std::byte, kHeaderBytes> bytes);

[[nodiscard]] std::array<std::byte, kNodeBytes> serialize_node(const DiskNode& node);
[[nodiscard]] DiskNode parse_node(std::span<const std::byte, kNodeBytes> bytes);

[[nodiscard]] std::array<std::byte, kColumnDescriptorBytes> serialize_column(const DiskColumn& column);
[[nodiscard]] DiskColumn parse_column(std::span<const std::byte, kColumnDescriptorBytes> bytes);

[[nodiscard]] Tree build_tree(std::uint64_t pointCount, std::uint32_t blockPoints);
[[nodiscard]] DiskNode shape_node(const Header& header, const Tree& tree, NodeId id);
void set_layout(Header& header, const Tree& tree);

[[nodiscard]] std::size_t attribute_payload_bytes(const model::AttributeSchema& schema);
void validate_schema_limits(const model::AttributeSchema& schema);

struct PreviewSource {
  std::size_t colorOffset = 0;
  int colorAttribute = -1;
  bool hasColor = false;
  bool color16 = false;
  std::size_t classificationOffset = 0;
  int classificationAttribute = -1;
  bool hasClassification = false;
  bool classification16 = false;
};

[[nodiscard]] PreviewSource preview_source(const model::AttributeSchema& schema);
[[nodiscard]] DisplaySample sample_from_attributes(const PreviewSource& source, const std::byte* attributes,
                                                   const model::Position3i& position, std::uint8_t colorShift);
[[nodiscard]] DisplaySample sample_from_block(const model::AttributeSchema& schema, const PreviewSource& source,
                                             const model::PointBlock& block, std::size_t row,
                                             std::uint8_t colorShift);

}  // namespace qoralis::npcf::detail
