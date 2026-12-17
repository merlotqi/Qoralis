#include "qoralis/npcf/dataset.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <numeric>
#include <utility>
#include <vector>

#include "qoralis/core/status.hpp"
#include "qoralis/npcf/detail/format_internal.hpp"

#ifdef QORALIS_NPCF_HAVE_LZ4
#include <lz4.h>
#endif

namespace qoralis::npcf {
using namespace detail;

namespace {
void extend_bounds(model::Position3i& lo, model::Position3i& hi, const model::Position3i& position) {
  for (std::size_t k = 0; k < 3; ++k) {
    if (position[k] < lo[k]) lo[k] = position[k];
    if (position[k] > hi[k]) hi[k] = position[k];
  }
}

std::uint64_t mix(std::uint64_t value) {
  value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
  value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
  return value ^ (value >> 31);
}

std::uint64_t fingerprint(model::PointId id, std::uint64_t row) {
  return mix(mix(id) ^ (row + 0x9e3779b97f4a7c15ULL));
}
}  // namespace

struct Dataset::Impl {
  struct DecodedBlock {
    std::vector<model::PointId> ids;
    model::PositionColumn positions;
    std::vector<model::AttributeColumn> attributes;
    model::GridBounds gridBounds;
  };

  mutable std::ifstream stream;
  mutable std::mutex io;
  mutable std::atomic<std::uint64_t> bytes{0};
  Header header;
  Metadata metadata;
  Tree tree;
  DiskNode root;
  PreviewSource previewSource;
  std::uint64_t length = 0;

  explicit Impl(const std::filesystem::path& path) : stream(path, std::ios::binary | std::ios::ate) {
    const auto end = stream.tellg();
    require(end >= 0, "Cannot open NPCF file", core::ErrorCode::IoError);
    length = static_cast<std::uint64_t>(end);
    require_corrupt(length >= kHeaderBytes, "Truncated NPCF header");
    std::array<std::byte, kHeaderBytes> headerBytes{};
    read(0, headerBytes.data(), headerBytes.size());
    header = parse_header(headerBytes);
    require(header.flags == 0, "Unsupported NPCF flags", core::ErrorCode::Unsupported);
    require_corrupt(header.schemaOffset == kHeaderBytes, "Invalid NPCF schema offset");
    require_corrupt(header.schemaBytes >= 8 && header.schemaBytes <= kMaxSchemaBytes, "Invalid NPCF schema size");
    require_corrupt(header.schemaBytes <= length - header.schemaOffset, "NPCF schema exceeds file bounds");
    std::vector<std::byte> schemaBytes(header.schemaBytes);
    read(header.schemaOffset, schemaBytes.data(), schemaBytes.size());
    require_corrupt(checksum(schemaBytes) == header.schemaHash, "NPCF schema checksum mismatch");
    model::AttributeSchema schema = parse_schema(schemaBytes);
    if (!header.grid.valid()) throw core::Error(core::ErrorCode::CorruptedData, "Invalid coordinate grid encoding");
    try {
      validate_schema_for_npcf(schema);
      validate_block_points(header.blockPoints, schema);
    } catch (const core::Error& error) {
      throw core::Error(core::ErrorCode::CorruptedData, error.detail());
    }
    require_corrupt(header.fileBytes == length, "NPCF file size mismatch");
    require_corrupt(header.pointCount <= kMaxPoints, "Too many points");
    require_corrupt(header.previewColorShift == 0 || header.previewColorShift == 8,
                    "Invalid preview color shift");
    require(header.extensionsOffset == 0 && header.extensionsBytes == 0,
            "Unsupported NPCF extensions", core::ErrorCode::Unsupported);
    if (header.pointCount != 0) {
      for (std::size_t k = 0; k < 3; ++k)
        require_corrupt(header.lo[k] <= header.hi[k], "Invalid global coordinate bounds");
    }
    tree = build_tree(header.pointCount, header.blockPoints);
    Header expected = header;
    set_layout(expected, tree);
    require_corrupt(header.blockCount == expected.blockCount && header.nodeCount == expected.nodeCount &&
                        header.rootOffset == expected.rootOffset &&
                        header.rootPreviewOffset == expected.rootPreviewOffset &&
                        header.directoryOffset == expected.directoryOffset &&
                        header.dataOffset == expected.dataOffset,
                    "Invalid NPCF directory layout");
    require_corrupt(header.idIndexOffset >= header.dataOffset && header.idIndexOffset <= length &&
                        length - header.idIndexOffset == index_bytes(header.pointCount),
                    "Invalid NPCF index layout");

    metadata.uuid = {};
    for (std::size_t i = 0; i < metadata.uuid.size(); ++i)
      metadata.uuid[i] = static_cast<std::uint8_t>(header.uuid[i]);
    metadata.grid = header.grid;
    metadata.gridBounds = {header.lo, header.hi};
    metadata.bounds = {header.grid.decode(header.lo), header.grid.decode(header.hi)};
    metadata.pointCount = header.pointCount;
    metadata.blockCount = header.blockCount;
    metadata.nodeCount = header.nodeCount;
    metadata.fileBytes = header.fileBytes;
    metadata.blockPoints = header.blockPoints;
    metadata.previewColorShift = header.previewColorShift;
    metadata.schema = std::move(schema);
    previewSource = preview_source(metadata.schema);
    if (header.nodeCount != 0) {
      root = load_node(header.nodeCount - 1);
      require_corrupt(root.lo == header.lo && root.hi == header.hi, "Root bounds mismatch");
    }
  }

  void read(std::uint64_t offset, void* destination, std::size_t size) const {
    require(offset <= length && size <= length - offset, "Read exceeds file bounds",
            core::ErrorCode::CorruptedData);
    if (size == 0) return;
    const std::lock_guard lock(io);
    stream.seekg(static_cast<std::streamoff>(offset));
    require_io(stream.good(), "Cannot seek NPCF file");
    stream.read(static_cast<char*>(destination), static_cast<std::streamsize>(size));
    require_io(stream.good(), "Cannot read NPCF file");
    bytes.fetch_add(size, std::memory_order_relaxed);
  }

  DiskNode load_node(NodeId id) const {
    const auto expected = shape_node(header, tree, id);
    std::array<std::byte, kNodeBytes> nodeBytes{};
    read(node_offset(header, id), nodeBytes.data(), nodeBytes.size());
    const DiskNode node = parse_node(nodeBytes);
    require_corrupt(node.firstRow == expected.firstRow && node.count == expected.count &&
                        node.displayCount == expected.displayCount && node.firstChild == expected.firstChild &&
                        node.childCount == expected.childCount && node.level == expected.level,
                    "Invalid node shape");
    for (std::size_t k = 0; k < 3; ++k)
      require_corrupt(node.lo[k] <= node.hi[k] && header.lo[k] <= node.lo[k] && node.hi[k] <= header.hi[k],
                      "Invalid node bounds");
    if (id == header.nodeCount - 1) {
      require_corrupt(node.offset == header.rootPreviewOffset, "Invalid root preview offset");
    } else {
      const std::uint64_t needed =
          node.level
              ? static_cast<std::uint64_t>(node.displayCount) * kPreviewEntryBytes
              : static_cast<std::uint64_t>(kColumnAttributeBase + metadata.schema.size()) *
                    kColumnDescriptorBytes;
      require_corrupt(node.offset >= header.dataOffset && node.offset <= header.idIndexOffset &&
                          needed <= header.idIndexOffset - node.offset,
                      "Invalid node payload range");
    }
    return node;
  }

  DiskNode get(NodeId id) const {
    if (id >= header.nodeCount) throw core::Error(core::ErrorCode::OutOfRange, "Node outside dataset");
    return id == header.nodeCount - 1 ? root : load_node(id);
  }

  std::vector<DiskColumn> columns(const DiskNode& node) const {
    if (node.level != 0)
      throw core::Error(core::ErrorCode::OutOfRange, "Expected a full-resolution block");
    const std::size_t columnCount = static_cast<std::size_t>(kColumnAttributeBase) + metadata.schema.size();
    const std::size_t tableBytes = columnCount * kColumnDescriptorBytes;
    require_corrupt(node.offset <= header.idIndexOffset && tableBytes <= header.idIndexOffset - node.offset,
                    "Column table exceeds file bounds");
    std::vector<std::byte> table(tableBytes);
    read(node.offset, table.data(), table.size());
    require_corrupt(checksum(table) == node.payloadHash, "NPCF column table checksum mismatch");
    std::vector<DiskColumn> columns;
    columns.reserve(columnCount);
    std::uint64_t position = node.offset + tableBytes;
    for (std::size_t i = 0; i < columnCount; ++i) {
      const DiskColumn column = parse_column(std::span<const std::byte, kColumnDescriptorBytes>(
          table.data() + i * kColumnDescriptorBytes, kColumnDescriptorBytes));
      require_corrupt(column.field == i, "Invalid column field order");
      std::uint64_t expectedRaw = 0;
      if (i == kColumnPointId) {
        expectedRaw = node.count * sizeof(model::PointId);
      } else if (i <= kColumnPositionZ) {
        expectedRaw = node.count * sizeof(std::int32_t);
      } else {
        const auto& attribute = metadata.schema[i - kColumnAttributeBase];
        expectedRaw = node.count * attribute.components * scalar_size(attribute.type);
      }
      require_corrupt(column.raw == expectedRaw && column.stored != 0 && column.offset == position &&
                          column.stored <= header.idIndexOffset - position,
                      "Invalid column descriptor");
      require_corrupt((column.codec == kCodecRaw && column.stored == column.raw) ||
                          (column.codec == kCodecLz4 && column.stored < column.raw),
                      "Invalid column codec");
#ifndef QORALIS_NPCF_HAVE_LZ4
      if (column.codec == kCodecLz4)
        throw core::Error(core::ErrorCode::Unsupported, "NPCF column requires unsupported LZ4 codec");
#endif
      position += column.stored;
      columns.push_back(column);
    }
    require_corrupt(position <= header.idIndexOffset, "Column payload exceeds file bounds");
    return columns;
  }

  void decompress(const DiskColumn& column, void* destination) const {
    if (column.codec == kCodecRaw) {
      read(column.offset, destination, column.raw);
    } else {
#ifdef QORALIS_NPCF_HAVE_LZ4
      std::vector<char> encoded(column.stored);
      read(column.offset, encoded.data(), encoded.size());
      const int decoded = LZ4_decompress_safe(encoded.data(), static_cast<char*>(destination),
                                              static_cast<int>(column.stored), static_cast<int>(column.raw));
      require_corrupt(decoded == static_cast<int>(column.raw), "Invalid LZ4 column");
#else
      (void)destination;
      throw core::Error(core::ErrorCode::Unsupported, "LZ4 decompression is not available");
#endif
    }
    require_corrupt(checksum(destination, column.raw) == column.hash, "Column checksum mismatch");
  }

  std::vector<std::byte> raw_column(const DiskColumn& column) const {
    std::vector<std::byte> raw(column.raw);
    decompress(column, raw.data());
    return raw;
  }

  model::AttributeColumn decode_attribute(const DiskColumn& column, std::size_t attributeIndex,
                                          std::size_t count) const {
    const auto& attribute = metadata.schema[attributeIndex];
    const std::size_t elementSize = scalar_size(attribute.type);
    const auto raw = raw_column(column);
    model::AttributeColumn result(attribute, count);
    for (std::size_t component = 0; component < attribute.components; ++component) {
      auto destination = result.component_bytes(component);
      std::memcpy(destination.data(), raw.data() + component * count * elementSize, count * elementSize);
    }
    return result;
  }

  DecodedBlock decode_block(const DiskNode& node, const std::vector<DiskColumn>& table,
                            std::span<const std::size_t> attributeIndices) const {
    const auto count = static_cast<std::size_t>(node.count);
    DecodedBlock result;
    {
      const auto raw = raw_column(table[kColumnPointId]);
      result.ids.resize(count);
      for (std::size_t i = 0; i < count; ++i) result.ids[i] = get_u64(raw.data() + i * 8);
    }
    result.positions = model::PositionColumn(count);
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const auto raw = raw_column(table[kColumnPositionX + axis]);
      auto destination = result.positions.component(axis);
      for (std::size_t i = 0; i < count; ++i) destination[i] = get_i32(raw.data() + i * 4);
    }
    result.attributes.reserve(attributeIndices.size());
    for (const auto attributeIndex : attributeIndices) {
      if (attributeIndex >= metadata.schema.size())
        throw core::Error(core::ErrorCode::OutOfRange, "Attribute index outside schema");
      result.attributes.push_back(
          decode_attribute(table[kColumnAttributeBase + attributeIndex], attributeIndex, count));
    }
    if (count != 0) {
      model::Position3i lo = result.positions.point(0);
      model::Position3i hi = lo;
      for (std::size_t i = 1; i < count; ++i) extend_bounds(lo, hi, result.positions.point(i));
      result.gridBounds = {lo, hi};
    }
    return result;
  }

  model::PointBlock read_block_full(const DiskNode& node, const std::vector<DiskColumn>& table) const {
    std::vector<std::size_t> indices(metadata.schema.size());
    std::iota(indices.begin(), indices.end(), 0);
    auto decoded = decode_block(node, table, indices);
    return model::PointBlock(std::move(decoded.ids), std::move(decoded.positions), std::move(decoded.attributes));
  }

  std::vector<DisplaySample> read_leaf_display(const DiskNode& node,
                                               const std::vector<DiskColumn>& table) const {
    const auto count = static_cast<std::size_t>(node.count);
    std::vector<DisplaySample> samples(count);
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const auto raw = raw_column(table[kColumnPositionX + axis]);
      for (std::size_t i = 0; i < count; ++i) samples[i].position[axis] = get_i32(raw.data() + i * 4);
    }
    if (previewSource.hasColor) {
      const auto attributeIndex = static_cast<std::size_t>(previewSource.colorAttribute);
      const auto raw = raw_column(table[kColumnAttributeBase + attributeIndex]);
      if (previewSource.color16) {
        const bool high = header.previewColorShift == 8;
        for (std::size_t i = 0; i < count; ++i) {
          const auto r = get_u16(raw.data() + (0 * count + i) * 2);
          const auto g = get_u16(raw.data() + (1 * count + i) * 2);
          const auto b = get_u16(raw.data() + (2 * count + i) * 2);
          samples[i].red = static_cast<std::uint8_t>(high ? (r >> 8) : (r & 0xff));
          samples[i].green = static_cast<std::uint8_t>(high ? (g >> 8) : (g & 0xff));
          samples[i].blue = static_cast<std::uint8_t>(high ? (b >> 8) : (b & 0xff));
        }
      } else {
        for (std::size_t i = 0; i < count; ++i) {
          samples[i].red = get_u8(raw.data() + 0 * count + i);
          samples[i].green = get_u8(raw.data() + 1 * count + i);
          samples[i].blue = get_u8(raw.data() + 2 * count + i);
        }
      }
    }
    if (previewSource.hasClassification) {
      const auto attributeIndex = static_cast<std::size_t>(previewSource.classificationAttribute);
      const auto raw = raw_column(table[kColumnAttributeBase + attributeIndex]);
      if (previewSource.classification16) {
        for (std::size_t i = 0; i < count; ++i)
          samples[i].classification = static_cast<std::uint8_t>(get_u16(raw.data() + i * 2) & 0xff);
      } else {
        for (std::size_t i = 0; i < count; ++i) samples[i].classification = get_u8(raw.data() + i);
      }
    }
    return samples;
  }

  std::vector<model::PointId> read_leaf_ids(const DiskNode& node, const std::vector<DiskColumn>& table) const {
    const auto count = static_cast<std::size_t>(node.count);
    const auto raw = raw_column(table[kColumnPointId]);
    std::vector<model::PointId> ids(count);
    for (std::size_t i = 0; i < count; ++i) {
      ids[i] = get_u64(raw.data() + i * 8);
      require_corrupt(ids[i] < header.pointCount, "Invalid display point ID");
    }
    return ids;
  }

  std::vector<std::uint64_t> index_page(std::uint64_t page) const {
    require(page < ceil_div(header.pointCount, kIndexPagePoints), "Index page outside dataset",
            core::ErrorCode::OutOfRange);
    const std::uint64_t count =
        std::min<std::uint64_t>(kIndexPagePoints, header.pointCount - page * kIndexPagePoints);
    const std::uint64_t offset = header.idIndexOffset + page * index_page_bytes();
    std::array<std::byte, 4> hashBytes{};
    read(offset + count * sizeof(std::uint64_t), hashBytes.data(), hashBytes.size());
    std::vector<std::byte> pageBytes(static_cast<std::size_t>(count) * sizeof(std::uint64_t));
    read(offset, pageBytes.data(), pageBytes.size());
    require_corrupt(get_u32(hashBytes.data()) == checksum(pageBytes), "NPCF index page checksum mismatch");
    std::vector<std::uint64_t> rows(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < rows.size(); ++i) {
      rows[i] = get_u64(pageBytes.data() + i * 8);
      require_corrupt(rows[i] < header.pointCount, "Invalid row in ID index");
    }
    return rows;
  }
};

Dataset::Dataset(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}

Dataset Dataset::open(const std::filesystem::path& path) { return Dataset(std::make_shared<Impl>(path)); }

const Metadata& Dataset::metadata() const { return impl_->metadata; }
std::uint64_t Dataset::bytesRead() const { return impl_->bytes.load(std::memory_order_relaxed); }

std::optional<NodeInfo> Dataset::root() const {
  if (impl_->header.nodeCount == 0) return std::nullopt;
  return node(impl_->header.nodeCount - 1);
}

NodeInfo Dataset::node(NodeId id) const {
  const auto node = impl_->get(id);
  return {id, node.firstChild, node.firstRow, node.count, node.displayCount, node.childCount, node.level,
          {node.lo, node.hi}};
}

std::vector<DisplaySample> Dataset::readDisplay(NodeId id) const {
  const auto node = impl_->get(id);
  if (node.level != 0) {
    const std::size_t bytes = static_cast<std::size_t>(node.displayCount) * kDisplaySampleBytes;
    std::vector<std::byte> raw(bytes);
    impl_->read(node.offset, raw.data(), raw.size());
    require_corrupt(checksum(raw) == node.payloadHash, "NPCF preview checksum mismatch");
    std::vector<DisplaySample> samples(node.displayCount);
    for (std::size_t i = 0; i < samples.size(); ++i) {
      const auto* source = raw.data() + i * kDisplaySampleBytes;
      samples[i].position = {get_i32(source), get_i32(source + 4), get_i32(source + 8)};
      samples[i].red = get_u8(source + 12);
      samples[i].green = get_u8(source + 13);
      samples[i].blue = get_u8(source + 14);
      samples[i].classification = get_u8(source + 15);
    }
    return samples;
  }
  return impl_->read_leaf_display(node, impl_->columns(node));
}

std::vector<model::PointId> Dataset::displayIds(NodeId id) const {
  const auto node = impl_->get(id);
  if (node.level != 0) {
    const std::size_t offset =
        node.offset + static_cast<std::size_t>(node.displayCount) * kDisplaySampleBytes;
    const std::size_t bytes = static_cast<std::size_t>(node.displayCount) * sizeof(model::PointId);
    std::vector<std::byte> raw(bytes);
    impl_->read(offset, raw.data(), raw.size());
    require_corrupt(checksum(raw) == node.idHash, "NPCF preview ID checksum mismatch");
    std::vector<model::PointId> ids(static_cast<std::size_t>(node.displayCount));
    for (std::size_t i = 0; i < ids.size(); ++i) ids[i] = get_u64(raw.data() + i * 8);
    for (const auto point : ids) require_corrupt(point < impl_->header.pointCount, "Invalid display point ID");
    return ids;
  }
  return impl_->read_leaf_ids(node, impl_->columns(node));
}

model::PointBlock Dataset::readBlock(std::uint64_t block) const {
  const auto node = impl_->get(block);
  if (node.level != 0)
    throw core::Error(core::ErrorCode::OutOfRange, "Expected a full-resolution block");
  return impl_->read_block_full(node, impl_->columns(node));
}

BlockData Dataset::readBlock(std::uint64_t block, std::span<const std::size_t> attribute_indices) const {
  const auto node = impl_->get(block);
  if (node.level != 0)
    throw core::Error(core::ErrorCode::OutOfRange, "Expected a full-resolution block");
  const auto table = impl_->columns(node);
  auto decoded = impl_->decode_block(node, table, attribute_indices);
  BlockData result;
  result.ids = std::move(decoded.ids);
  result.positions = std::move(decoded.positions);
  result.attributeIndices.assign(attribute_indices.begin(), attribute_indices.end());
  result.attributes = std::move(decoded.attributes);
  result.gridBounds = decoded.gridBounds;
  return result;
}

model::AttributeColumn Dataset::readColumn(std::uint64_t block, std::size_t attributeIndex) const {
  if (attributeIndex >= impl_->metadata.schema.size())
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute index outside schema");
  const auto node = impl_->get(block);
  if (node.level != 0)
    throw core::Error(core::ErrorCode::OutOfRange, "Expected a full-resolution block");
  const auto table = impl_->columns(node);
  return impl_->decode_attribute(table[kColumnAttributeBase + attributeIndex], attributeIndex,
                                 static_cast<std::size_t>(node.count));
}

Location Dataset::locate(model::PointId id) const {
  if (id >= impl_->header.pointCount)
    throw core::Error(core::ErrorCode::OutOfRange, "Point outside dataset");
  const auto page = impl_->index_page(id / kIndexPagePoints);
  const auto row = page[static_cast<std::size_t>(id % kIndexPagePoints)];
  return {row / impl_->header.blockPoints, static_cast<std::uint32_t>(row % impl_->header.blockPoints)};
}

PointRecord Dataset::readPoint(model::PointId id) const {
  const auto location = locate(id);
  const auto node = impl_->get(location.block);
  if (node.level != 0)
    throw core::Error(core::ErrorCode::OutOfRange, "Expected a full-resolution block");
  const auto count = static_cast<std::size_t>(node.count);
  if (location.row >= count)
    throw core::Error(core::ErrorCode::CorruptedData, "Invalid point location");
  const auto table = impl_->columns(node);
  {
    const auto raw = impl_->raw_column(table[kColumnPointId]);
    const auto pointId = get_u64(raw.data() + static_cast<std::size_t>(location.row) * 8);
    require_corrupt(pointId == id, "Point ID index does not match block");
  }
  PointRecord record;
  record.id = id;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    const auto raw = impl_->raw_column(table[kColumnPositionX + axis]);
    record.position[axis] = get_i32(raw.data() + static_cast<std::size_t>(location.row) * 4);
  }
  record.attributes.resize(attribute_bytes(impl_->metadata.schema));
  std::size_t offset = 0;
  for (std::size_t i = 0; i < impl_->metadata.schema.size(); ++i) {
    const auto& attribute = impl_->metadata.schema[i];
    const std::size_t elementSize = scalar_size(attribute.type);
    const auto raw = impl_->raw_column(table[kColumnAttributeBase + i]);
    for (std::size_t component = 0; component < attribute.components; ++component) {
      const auto sourceOffset = (component * count + static_cast<std::size_t>(location.row)) * elementSize;
      std::memcpy(record.attributes.data() + offset + component * elementSize, raw.data() + sourceOffset,
                  elementSize);
    }
    offset += elementSize * attribute.components;
  }
  return record;
}

void Dataset::verify() const {
  const auto& state = *impl_;
  const auto& header = state.header;
  if (header.nodeCount == 0) {
    require_corrupt(header.pointCount == 0, "Empty dataset has points");
    return;
  }
  std::uint64_t pairs = 0;
  std::uint64_t totalPoints = 0;

  struct ActivePreview {
    DiskNode node;
    std::vector<DisplaySample> samples;
    std::vector<model::PointId> ids;
    std::size_t next = 0;
  };

  std::vector<ActivePreview> active;
  const auto traverse = [&](auto&& self, NodeId id) -> DiskNode {
    const auto node = state.get(id);
    model::Position3i lo{};
    model::Position3i hi{};
    if (node.level != 0) {
      active.push_back({node, readDisplay(id), displayIds(id), 0});
      for (std::uint32_t i = 0; i < node.childCount; ++i) {
        const auto child = self(self, node.firstChild + i);
        if (i == 0) {
          lo = child.lo;
          hi = child.hi;
        } else {
          extend_bounds(lo, hi, child.lo);
          extend_bounds(lo, hi, child.hi);
        }
      }
      require_corrupt(active.back().next == node.displayCount, "Incomplete preview");
      active.pop_back();
    } else {
      const auto block = state.read_block_full(node, state.columns(node));
      require_corrupt(block.size() == node.count, "Block point count mismatch");
      require_corrupt(!block.empty(), "Empty leaf block");
      lo = hi = block.positions().point(0);
      for (std::size_t i = 0; i < block.size(); ++i) {
        const auto point = block.ids()[i];
        require_corrupt(point < header.pointCount, "Invalid point ID");
        pairs += fingerprint(point, node.firstRow + i);
        extend_bounds(lo, hi, block.positions().point(i));
      }
      totalPoints += block.size();
      for (auto& preview : active) {
        const auto& parent = preview.node;
        while (preview.next < parent.displayCount) {
          const auto row = parent.firstRow + (2 * preview.next + 1) * parent.count / (2 * parent.displayCount);
          if (row >= node.firstRow + node.count) break;
          const auto index = static_cast<std::size_t>(row - node.firstRow);
          const auto sample =
              sample_from_block(state.metadata.schema, state.previewSource, block, index, header.previewColorShift);
          require_corrupt(preview.ids[preview.next] == block.ids()[index] &&
                              sample == preview.samples[preview.next],
                          "Preview does not match source point");
          ++preview.next;
        }
      }
    }
    require_corrupt(lo == node.lo && hi == node.hi, "Node bounds do not match points");
    return node;
  };

  traverse(traverse, header.nodeCount - 1);
  require_corrupt(totalPoints == header.pointCount, "Dataset point count mismatch");
  model::PointId id = 0;
  for (std::uint64_t page = 0; id < header.pointCount; ++page) {
    for (const auto row : state.index_page(page)) {
      pairs -= fingerprint(id++, row);
    }
  }
  require_corrupt(pairs == 0, "Point ID index mismatch");
}

}  // namespace qoralis::npcf
