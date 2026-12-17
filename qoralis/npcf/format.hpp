#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "qoralis/model/attribute.hpp"
#include "qoralis/model/grid.hpp"
#include "qoralis/model/position.hpp"
#include "qoralis/model/types.hpp"

namespace qoralis::npcf {

using NodeId = std::uint64_t;

inline constexpr std::array<std::uint8_t, 8> kMagic{'N', 'P', 'C', 'F', 13, 10, 26, 10};
inline constexpr std::uint16_t kFormatMajor = 0;
inline constexpr std::uint16_t kFormatMinor = 2;
inline constexpr std::size_t kHeaderBytes = 256;
inline constexpr std::size_t kNodeBytes = 80;
inline constexpr std::size_t kColumnDescriptorBytes = 24;
inline constexpr std::size_t kDisplaySampleBytes = 16;
inline constexpr std::uint32_t kPreviewPoints = 16384;
inline constexpr std::uint32_t kIndexPagePoints = 4096;
inline constexpr std::uint32_t kTreeFanout = 8;

struct Metadata {
  std::array<std::uint8_t, 16> uuid{};
  model::GridEncoding grid;
  model::GridBounds gridBounds;
  model::WorldBounds bounds;
  std::uint64_t pointCount = 0;
  std::uint64_t blockCount = 0;
  std::uint64_t nodeCount = 0;
  std::uint64_t fileBytes = 0;
  std::uint32_t blockPoints = 0;
  std::uint8_t previewColorShift = 0;
  model::AttributeSchema schema;
};

struct NodeInfo {
  NodeId id = 0;
  std::uint64_t firstChild = 0;
  std::uint64_t firstRow = 0;
  std::uint64_t pointCount = 0;
  std::uint32_t displayCount = 0;
  std::uint8_t childCount = 0;
  std::uint8_t level = 0;
  model::GridBounds gridBounds;

  [[nodiscard]] bool leaf() const noexcept { return childCount == 0; }
};

struct DisplaySample {
  model::Position3i position{};
  std::uint8_t red = 0;
  std::uint8_t green = 0;
  std::uint8_t blue = 0;
  std::uint8_t classification = 0;

  bool operator==(const DisplaySample&) const = default;
};

struct Location {
  std::uint64_t block = 0;
  std::uint32_t row = 0;
};

struct PointRecord {
  model::PointId id = 0;
  model::Position3i position{};
  // Attribute values in the compact row layout used by Writer::append:
  // attributes in schema order, components contiguous, little-endian scalars.
  std::vector<std::byte> attributes;
};

// Decoded leaf block with optional attribute projection.
struct BlockData {
  std::vector<model::PointId> ids;
  model::PositionColumn positions;
  std::vector<std::size_t> attributeIndices;
  std::vector<model::AttributeColumn> attributes;
  model::GridBounds gridBounds;
};

// Size of one point's attribute payload in the compact row layout.
[[nodiscard]] std::size_t attribute_bytes(const model::AttributeSchema& schema);

// Offset of an attribute inside one point's compact attribute payload.
[[nodiscard]] std::size_t attribute_offset(const model::AttributeSchema& schema, std::size_t attribute_index);

}  // namespace qoralis::npcf
