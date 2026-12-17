#include "format_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace qoralis::npcf::detail {
namespace {
void append_u8(std::vector<std::byte>& bytes, std::uint8_t value) {
  bytes.push_back(static_cast<std::byte>(value));
}

void append_u16(std::vector<std::byte>& bytes, std::uint16_t value) {
  const auto offset = bytes.size();
  bytes.resize(offset + 2);
  put_u16(bytes.data() + offset, value);
}

void append_u32(std::vector<std::byte>& bytes, std::uint32_t value) {
  const auto offset = bytes.size();
  bytes.resize(offset + 4);
  put_u32(bytes.data() + offset, value);
}

void append_bytes(std::vector<std::byte>& bytes, const void* data, std::size_t size) {
  const auto offset = bytes.size();
  bytes.resize(offset + size);
  if (size) std::memcpy(bytes.data() + offset, data, size);
}
}  // namespace

void validate_grid(const model::GridEncoding& grid) {
  require(grid.valid(), "Invalid coordinate grid encoding");
}

void validate_schema_limits(const model::AttributeSchema& schema) {
  require(schema.size() <= 65535 - kColumnAttributeBase, "Too many attributes in schema");
  require(attribute_payload_bytes(schema) <= kMaxBlockBytes, "Schema row size exceeds limit");
}

void validate_schema_for_npcf(const model::AttributeSchema& schema) {
  validate_schema_limits(schema);
  const auto bytes = serialize_schema(schema);
  require(bytes.size() <= kMaxSchemaBytes, "Serialized schema exceeds limit");
}

void validate_block_points(std::uint32_t blockPoints, const model::AttributeSchema& schema) {
  validate_schema_limits(schema);
  require(blockPoints != 0 && blockPoints <= kMaxBlockPoints, "Invalid block point capacity");
  const std::uint64_t rowBytes = kRowAttributesOffset + attribute_payload_bytes(schema);
  require(static_cast<std::uint64_t>(blockPoints) * rowBytes <= kMaxBlockBytes, "Invalid block size");
}

std::size_t attribute_payload_bytes(const model::AttributeSchema& schema) {
  std::size_t total = 0;
  for (const auto& attribute : schema.attributes()) {
    const std::size_t width = scalar_size(attribute.type) * attribute.components;
    if (total > std::numeric_limits<std::size_t>::max() - width) throw std::overflow_error("Attribute row overflow");
    total += width;
  }
  return total;
}

std::vector<std::byte> serialize_schema(const model::AttributeSchema& schema) {
  validate_schema_limits(schema);
  std::vector<std::byte> bytes;
  append_u32(bytes, static_cast<std::uint32_t>(schema.size()));
  append_u32(bytes, 0);
  for (const auto& attribute : schema.attributes()) {
    append_u16(bytes, static_cast<std::uint16_t>(attribute.type));
    append_u16(bytes, static_cast<std::uint16_t>(attribute.semantic));
    append_u8(bytes, attribute.components);
    append_u8(bytes, 0);
    append_u8(bytes, 0);
    append_u8(bytes, 0);
    require(attribute.name.size() <= std::numeric_limits<std::uint32_t>::max(), "Attribute name too long");
    append_u32(bytes, static_cast<std::uint32_t>(attribute.name.size()));
    append_bytes(bytes, attribute.name.data(), attribute.name.size());
  }
  require(bytes.size() <= kMaxSchemaBytes, "Serialized schema exceeds limit");
  return bytes;
}

model::AttributeSchema parse_schema(std::span<const std::byte> bytes) {
  require(bytes.size() >= 8, "Truncated schema section");
  const std::uint32_t count = get_u32(bytes.data());
  require(count <= 65535 - kColumnAttributeBase, "Invalid attribute count");
  std::size_t offset = 8;
  std::vector<model::Attribute> attributes;
  attributes.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    require(offset + 12 <= bytes.size(), "Truncated attribute record");
    const auto type = static_cast<model::ScalarType>(get_u16(bytes.data() + offset));
    const auto semantic = static_cast<model::AttributeSemantic>(get_u16(bytes.data() + offset + 2));
    const std::uint8_t components = get_u8(bytes.data() + offset + 4);
    const std::uint32_t nameLength = get_u32(bytes.data() + offset + 8);
    offset += 12;
    require(nameLength <= bytes.size() - offset, "Truncated attribute name");
    std::string name(reinterpret_cast<const char*>(bytes.data() + offset), nameLength);
    offset += nameLength;
    attributes.push_back({std::move(name), semantic, type, components});
  }
  require(offset == bytes.size(), "Trailing bytes in schema section");
  return model::AttributeSchema(std::move(attributes));
}

std::array<std::byte, kHeaderBytes> serialize_header(const Header& header) {
  std::array<std::byte, kHeaderBytes> bytes{};
  for (std::size_t i = 0; i < kMagic.size(); ++i) bytes[i] = static_cast<std::byte>(kMagic[i]);
  put_u16(bytes.data() + 8, kFormatMajor);
  put_u16(bytes.data() + 10, kFormatMinor);
  put_u32(bytes.data() + 12, static_cast<std::uint32_t>(kHeaderBytes));
  std::memcpy(bytes.data() + 16, header.uuid.data(), header.uuid.size());
  put_u64(bytes.data() + 32, header.fileBytes);
  put_u64(bytes.data() + 40, header.pointCount);
  put_u64(bytes.data() + 48, header.blockCount);
  put_u64(bytes.data() + 56, header.nodeCount);
  put_u32(bytes.data() + 64, header.blockPoints);
  put_u32(bytes.data() + 68, header.flags);
  put_u64(bytes.data() + 72, header.schemaOffset);
  put_u32(bytes.data() + 80, header.schemaBytes);
  put_u32(bytes.data() + 84, header.schemaHash);
  put_u64(bytes.data() + 88, header.rootOffset);
  put_u64(bytes.data() + 96, header.rootPreviewOffset);
  put_u64(bytes.data() + 104, header.directoryOffset);
  put_u64(bytes.data() + 112, header.dataOffset);
  put_u64(bytes.data() + 120, header.idIndexOffset);
  put_u64(bytes.data() + 128, header.extensionsOffset);
  put_u64(bytes.data() + 136, header.extensionsBytes);
  for (std::size_t k = 0; k < 3; ++k) put_f64(bytes.data() + 144 + k * 8, header.grid.offset[k]);
  for (std::size_t k = 0; k < 3; ++k) put_f64(bytes.data() + 168 + k * 8, header.grid.scale[k]);
  for (std::size_t k = 0; k < 3; ++k) put_i32(bytes.data() + 192 + k * 4, header.lo[k]);
  for (std::size_t k = 0; k < 3; ++k) put_i32(bytes.data() + 204 + k * 4, header.hi[k]);
  put_u8(bytes.data() + 216, header.previewColorShift);
  put_u32(bytes.data() + 252, checksum(bytes.data(), 252));
  return bytes;
}

Header parse_header(std::span<const std::byte, kHeaderBytes> bytes) {
  require(std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) == 0, "File is not NPCF");
  require(get_u16(bytes.data() + 8) == kFormatMajor && get_u16(bytes.data() + 10) == kFormatMinor,
          "Unsupported NPCF version");
  require(get_u32(bytes.data() + 12) == kHeaderBytes, "Invalid NPCF header size");
  require(get_u32(bytes.data() + 252) == checksum(bytes.data(), 252), "NPCF header checksum mismatch");
  Header header;
  std::memcpy(header.uuid.data(), bytes.data() + 16, header.uuid.size());
  header.fileBytes = get_u64(bytes.data() + 32);
  header.pointCount = get_u64(bytes.data() + 40);
  header.blockCount = get_u64(bytes.data() + 48);
  header.nodeCount = get_u64(bytes.data() + 56);
  header.blockPoints = get_u32(bytes.data() + 64);
  header.flags = get_u32(bytes.data() + 68);
  header.schemaOffset = get_u64(bytes.data() + 72);
  header.schemaBytes = get_u32(bytes.data() + 80);
  header.schemaHash = get_u32(bytes.data() + 84);
  header.rootOffset = get_u64(bytes.data() + 88);
  header.rootPreviewOffset = get_u64(bytes.data() + 96);
  header.directoryOffset = get_u64(bytes.data() + 104);
  header.dataOffset = get_u64(bytes.data() + 112);
  header.idIndexOffset = get_u64(bytes.data() + 120);
  header.extensionsOffset = get_u64(bytes.data() + 128);
  header.extensionsBytes = get_u64(bytes.data() + 136);
  for (std::size_t k = 0; k < 3; ++k) header.grid.offset[k] = get_f64(bytes.data() + 144 + k * 8);
  for (std::size_t k = 0; k < 3; ++k) header.grid.scale[k] = get_f64(bytes.data() + 168 + k * 8);
  for (std::size_t k = 0; k < 3; ++k) header.lo[k] = get_i32(bytes.data() + 192 + k * 4);
  for (std::size_t k = 0; k < 3; ++k) header.hi[k] = get_i32(bytes.data() + 204 + k * 4);
  header.previewColorShift = get_u8(bytes.data() + 216);
  return header;
}

std::array<std::byte, kNodeBytes> serialize_node(const DiskNode& node) {
  std::array<std::byte, kNodeBytes> bytes{};
  put_u64(bytes.data() + 0, node.firstRow);
  put_u64(bytes.data() + 8, node.count);
  put_u64(bytes.data() + 16, node.firstChild);
  put_u64(bytes.data() + 24, node.offset);
  for (std::size_t k = 0; k < 3; ++k) put_i32(bytes.data() + 32 + k * 4, node.lo[k]);
  for (std::size_t k = 0; k < 3; ++k) put_i32(bytes.data() + 44 + k * 4, node.hi[k]);
  put_u32(bytes.data() + 56, node.displayCount);
  put_u32(bytes.data() + 60, node.payloadHash);
  put_u32(bytes.data() + 64, node.idHash);
  put_u8(bytes.data() + 68, node.level);
  put_u8(bytes.data() + 69, node.childCount);
  put_u32(bytes.data() + 76, checksum(bytes.data(), 76));
  return bytes;
}

DiskNode parse_node(std::span<const std::byte, kNodeBytes> bytes) {
  require(get_u32(bytes.data() + 76) == checksum(bytes.data(), 76), "NPCF node checksum mismatch");
  DiskNode node;
  node.firstRow = get_u64(bytes.data() + 0);
  node.count = get_u64(bytes.data() + 8);
  node.firstChild = get_u64(bytes.data() + 16);
  node.offset = get_u64(bytes.data() + 24);
  for (std::size_t k = 0; k < 3; ++k) node.lo[k] = get_i32(bytes.data() + 32 + k * 4);
  for (std::size_t k = 0; k < 3; ++k) node.hi[k] = get_i32(bytes.data() + 44 + k * 4);
  node.displayCount = get_u32(bytes.data() + 56);
  node.payloadHash = get_u32(bytes.data() + 60);
  node.idHash = get_u32(bytes.data() + 64);
  node.level = get_u8(bytes.data() + 68);
  node.childCount = get_u8(bytes.data() + 69);
  return node;
}

std::array<std::byte, kColumnDescriptorBytes> serialize_column(const DiskColumn& column) {
  std::array<std::byte, kColumnDescriptorBytes> bytes{};
  put_u64(bytes.data() + 0, column.offset);
  put_u32(bytes.data() + 8, column.stored);
  put_u32(bytes.data() + 12, column.raw);
  put_u32(bytes.data() + 16, column.hash);
  put_u16(bytes.data() + 20, column.field);
  put_u8(bytes.data() + 22, column.codec);
  return bytes;
}

DiskColumn parse_column(std::span<const std::byte, kColumnDescriptorBytes> bytes) {
  require(get_u8(bytes.data() + 23) == 0, "Invalid column descriptor reserved field");
  DiskColumn column;
  column.offset = get_u64(bytes.data() + 0);
  column.stored = get_u32(bytes.data() + 8);
  column.raw = get_u32(bytes.data() + 12);
  column.hash = get_u32(bytes.data() + 16);
  column.field = get_u16(bytes.data() + 20);
  column.codec = get_u8(bytes.data() + 22);
  return column;
}

Tree build_tree(std::uint64_t pointCount, std::uint32_t blockPoints) {
  require(pointCount <= kMaxPoints, "Too many points");
  if (pointCount == 0) return {};
  Tree tree{{0, ceil_div(pointCount, blockPoints), blockPoints}};
  do {
    const auto previous = tree.back();
    tree.push_back({previous.first + previous.count, ceil_div(previous.count, kTreeFanout),
                    previous.span * kTreeFanout});
  } while (tree.back().count > 1);
  return tree;
}

DiskNode shape_node(const Header& header, const Tree& tree, NodeId id) {
  require(id < header.nodeCount, "Invalid NPCF node ID");
  std::size_t level = 0;
  while (level + 1 < tree.size() && id >= tree[level + 1].first) ++level;
  const auto index = id - tree[level].first;
  DiskNode node;
  node.level = static_cast<std::uint8_t>(level);
  node.firstRow = index * tree[level].span;
  node.count = std::min(header.pointCount - node.firstRow, tree[level].span);
  node.displayCount = static_cast<std::uint32_t>(level ? std::min<std::uint64_t>(node.count, kPreviewPoints)
                                                         : node.count);
  if (level != 0) {
    const auto& previous = tree[level - 1];
    node.firstChild = previous.first + index * kTreeFanout;
    node.childCount = static_cast<std::uint8_t>(
        std::min<std::uint64_t>(kTreeFanout, previous.count - index * kTreeFanout));
  }
  return node;
}

void set_layout(Header& header, const Tree& tree) {
  header.blockCount = tree.empty() ? 0 : tree.front().count;
  header.nodeCount = tree.empty() ? 0 : tree.back().first + tree.back().count;
  if (header.nodeCount == 0) {
    header.rootOffset = kHeaderBytes + header.schemaBytes;
    header.rootPreviewOffset = header.rootOffset;
    header.directoryOffset = header.rootPreviewOffset;
    header.dataOffset = header.directoryOffset;
  } else {
    header.rootOffset = kHeaderBytes + header.schemaBytes;
    header.rootPreviewOffset = header.rootOffset + kNodeBytes;
    const std::uint64_t rootPreviewCount = std::min<std::uint64_t>(header.pointCount, kPreviewPoints);
    header.directoryOffset = header.rootPreviewOffset + rootPreviewCount * kPreviewEntryBytes;
    header.dataOffset = header.directoryOffset + (header.nodeCount - 1) * kNodeBytes;
  }
  (void)tree;
}

PreviewSource preview_source(const model::AttributeSchema& schema) {
  PreviewSource source;
  if (const auto color = schema.find(model::AttributeSemantic::Color)) {
    const auto& attribute = schema[*color];
    if (attribute.components >= 3 &&
        (attribute.type == model::ScalarType::UInt8 || attribute.type == model::ScalarType::UInt16)) {
      source.hasColor = true;
      source.color16 = attribute.type == model::ScalarType::UInt16;
      std::size_t offset = 0;
      for (std::size_t i = 0; i < *color; ++i)
        offset += scalar_size(schema[i].type) * schema[i].components;
      source.colorOffset = offset;
    }
  }
  if (const auto classification = schema.find(model::AttributeSemantic::Classification)) {
    const auto& attribute = schema[*classification];
    if (attribute.type == model::ScalarType::UInt8 || attribute.type == model::ScalarType::UInt16) {
      source.hasClassification = true;
      source.classification16 = attribute.type == model::ScalarType::UInt16;
      std::size_t offset = 0;
      for (std::size_t i = 0; i < *classification; ++i)
        offset += scalar_size(schema[i].type) * schema[i].components;
      source.classificationOffset = offset;
    }
  }
  return source;
}

DisplaySample sample_from_attributes(const PreviewSource& source, const std::byte* attributes,
                                     const model::Position3i& position, std::uint8_t colorShift) {
  DisplaySample sample;
  sample.position = position;
  if (source.hasColor) {
    if (source.color16) {
      const auto r = get_u16(attributes + source.colorOffset);
      const auto g = get_u16(attributes + source.colorOffset + 2);
      const auto b = get_u16(attributes + source.colorOffset + 4);
      const bool high = colorShift == 8;
      sample.red = static_cast<std::uint8_t>(high ? (r >> 8) : (r & 0xff));
      sample.green = static_cast<std::uint8_t>(high ? (g >> 8) : (g & 0xff));
      sample.blue = static_cast<std::uint8_t>(high ? (b >> 8) : (b & 0xff));
    } else {
      sample.red = get_u8(attributes + source.colorOffset);
      sample.green = get_u8(attributes + source.colorOffset + 1);
      sample.blue = get_u8(attributes + source.colorOffset + 2);
    }
  }
  if (source.hasClassification) {
    if (source.classification16) {
      sample.classification = static_cast<std::uint8_t>(get_u16(attributes + source.classificationOffset) & 0xff);
    } else {
      sample.classification = get_u8(attributes + source.classificationOffset);
    }
  }
  return sample;
}

DisplaySample sample_from_block(const model::AttributeSchema& schema, const PreviewSource& source,
                                const model::PointBlock& block, std::size_t row, std::uint8_t colorShift) {
  DisplaySample sample;
  sample.position = block.positions().point(row);
  if (source.hasColor && source.colorOffset != 0) {
    // Locate the color attribute through its byte offset in the row layout.
    std::size_t offset = 0;
    for (std::size_t i = 0; i < schema.size(); ++i) {
      if (offset == source.colorOffset) {
        const auto& column = block.attribute(i);
        if (source.color16) {
          const auto r = column.component<std::uint16_t>(0)[row];
          const auto g = column.component<std::uint16_t>(1)[row];
          const auto b = column.component<std::uint16_t>(2)[row];
          const bool high = colorShift == 8;
          sample.red = static_cast<std::uint8_t>(high ? (r >> 8) : (r & 0xff));
          sample.green = static_cast<std::uint8_t>(high ? (g >> 8) : (g & 0xff));
          sample.blue = static_cast<std::uint8_t>(high ? (b >> 8) : (b & 0xff));
        } else {
          sample.red = column.component<std::uint8_t>(0)[row];
          sample.green = column.component<std::uint8_t>(1)[row];
          sample.blue = column.component<std::uint8_t>(2)[row];
        }
        break;
      }
      offset += scalar_size(schema[i].type) * schema[i].components;
    }
  } else if (source.hasColor && source.colorOffset == 0) {
    const auto& column = block.attribute(0);
    if (source.color16) {
      const auto r = column.component<std::uint16_t>(0)[row];
      const auto g = column.component<std::uint16_t>(1)[row];
      const auto b = column.component<std::uint16_t>(2)[row];
      const bool high = colorShift == 8;
      sample.red = static_cast<std::uint8_t>(high ? (r >> 8) : (r & 0xff));
      sample.green = static_cast<std::uint8_t>(high ? (g >> 8) : (g & 0xff));
      sample.blue = static_cast<std::uint8_t>(high ? (b >> 8) : (b & 0xff));
    } else {
      sample.red = column.component<std::uint8_t>(0)[row];
      sample.green = column.component<std::uint8_t>(1)[row];
      sample.blue = column.component<std::uint8_t>(2)[row];
    }
  }
  if (source.hasClassification) {
    std::size_t offset = 0;
    for (std::size_t i = 0; i < schema.size(); ++i) {
      if (offset == source.classificationOffset) {
        const auto& column = block.attribute(i);
        if (source.classification16) {
          sample.classification = static_cast<std::uint8_t>(column.component<std::uint16_t>(0)[row] & 0xff);
        } else {
          sample.classification = column.component<std::uint8_t>(0)[row];
        }
        break;
      }
      offset += scalar_size(schema[i].type) * schema[i].components;
    }
  }
  return sample;
}

}  // namespace qoralis::npcf::detail
