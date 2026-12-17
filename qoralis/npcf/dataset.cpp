#include "qoralis/npcf/dataset.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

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
    require(end >= 0, "Cannot open NPCF file");
    length = static_cast<std::uint64_t>(end);
    require(length >= kHeaderBytes, "Truncated NPCF header");
    std::array<std::byte, kHeaderBytes> headerBytes{};
    read(0, headerBytes.data(), headerBytes.size());
    header = parse_header(headerBytes);
    require(header.flags == 0, "Unsupported NPCF flags");
    require(header.schemaOffset == kHeaderBytes, "Invalid NPCF schema offset");
    require(header.schemaBytes >= 8 && header.schemaBytes <= kMaxSchemaBytes, "Invalid NPCF schema size");
    require(header.schemaBytes <= length - header.schemaOffset, "NPCF schema exceeds file bounds");
    std::vector<std::byte> schemaBytes(header.schemaBytes);
    read(header.schemaOffset, schemaBytes.data(), schemaBytes.size());
    require(checksum(schemaBytes) == header.schemaHash, "NPCF schema checksum mismatch");
    model::AttributeSchema schema = parse_schema(schemaBytes);
    validate_schema_for_npcf(schema);
    validate_grid(header.grid);
    validate_block_points(header.blockPoints, schema);
    require(header.fileBytes == length, "NPCF file size mismatch");
    require(header.pointCount <= kMaxPoints, "Too many points");
    require(header.previewColorShift == 0 || header.previewColorShift == 8,
            "Invalid preview color shift");
    require(header.extensionsOffset == 0 && header.extensionsBytes == 0,
            "Unsupported NPCF extensions");
    if (header.pointCount != 0) {
      for (std::size_t k = 0; k < 3; ++k)
        require(header.lo[k] <= header.hi[k], "Invalid global coordinate bounds");
    }
    tree = build_tree(header.pointCount, header.blockPoints);
    Header expected = header;
    set_layout(expected, tree);
    require(header.blockCount == expected.blockCount && header.nodeCount == expected.nodeCount &&
                header.rootOffset == expected.rootOffset &&
                header.rootPreviewOffset == expected.rootPreviewOffset &&
                header.directoryOffset == expected.directoryOffset &&
                header.dataOffset == expected.dataOffset,
            "Invalid NPCF directory layout");
    require(header.idIndexOffset >= header.dataOffset && header.idIndexOffset <= length &&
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
      require(root.lo == header.lo && root.hi == header.hi, "Root bounds mismatch");
    }
  }

  void read(std::uint64_t offset, void* destination, std::size_t size) const {
    require(offset <= length && size <= length - offset, "Read exceeds file bounds");
    if (size == 0) return;
    const std::lock_guard lock(io);
    stream.seekg(static_cast<std::streamoff>(offset));
    stream.read(static_cast<char*>(destination), static_cast<std::streamsize>(size));
    require(stream.good(), "Cannot read NPCF file");
    bytes.fetch_add(size, std::memory_order_relaxed);
  }

  DiskNode load_node(NodeId id) const {
    const auto expected = shape_node(header, tree, id);
    std::array<std::byte, kNodeBytes> nodeBytes{};
    read(node_offset(header, id), nodeBytes.data(), nodeBytes.size());
    const DiskNode node = parse_node(nodeBytes);
    require(node.firstRow == expected.firstRow && node.count == expected.count &&
                node.displayCount == expected.displayCount && node.firstChild == expected.firstChild &&
                node.childCount == expected.childCount && node.level == expected.level,
            "Invalid node shape");
    for (std::size_t k = 0; k < 3; ++k)
      require(node.lo[k] <= node.hi[k] && header.lo[k] <= node.lo[k] && node.hi[k] <= header.hi[k],
              "Invalid node bounds");
    if (id == header.nodeCount - 1) {
      require(node.offset == header.rootPreviewOffset, "Invalid root preview offset");
    } else {
      const std::uint64_t needed = node.level
                                       ? static_cast<std::uint64_t>(node.displayCount) * kPreviewEntryBytes
                                       : static_cast<std::uint64_t>(kColumnAttributeBase + metadata.schema.size()) *
                                             kColumnDescriptorBytes;
      require(node.offset >= header.dataOffset && node.offset <= header.idIndexOffset &&
                  needed <= header.idIndexOffset - node.offset,
              "Invalid node payload range");
    }
    return node;
  }

  DiskNode get(NodeId id) const {
    if (id >= header.nodeCount) throw std::out_of_range("Node outside dataset");
    return id == header.nodeCount - 1 ? root : load_node(id);
  }

  std::vector<DiskColumn> columns(const DiskNode& node) const {
    if (node.level != 0) throw std::out_of_range("Expected a full-resolution block");
    const std::size_t columnCount = static_cast<std::size_t>(kColumnAttributeBase) + metadata.schema.size();
    const std::size_t tableBytes = columnCount * kColumnDescriptorBytes;
    require(node.offset <= header.idIndexOffset && tableBytes <= header.idIndexOffset - node.offset,
            "Column table exceeds file bounds");
    std::vector<std::byte> table(tableBytes);
    read(node.offset, table.data(), table.size());
    require(checksum(table) == node.payloadHash, "NPCF column table checksum mismatch");
    std::vector<DiskColumn> columns;
    columns.reserve(columnCount);
    std::uint64_t position = node.offset + tableBytes;
    for (std::size_t i = 0; i < columnCount; ++i) {
      const DiskColumn column = parse_column(std::span<const std::byte, kColumnDescriptorBytes>(
          table.data() + i * kColumnDescriptorBytes, kColumnDescriptorBytes));
      require(column.field == i, "Invalid column field order");
      std::uint64_t expectedRaw = 0;
      if (i == kColumnPointId) {
        expectedRaw = node.count * sizeof(model::PointId);
      } else if (i <= kColumnPositionZ) {
        expectedRaw = node.count * sizeof(std::int32_t);
      } else {
        const auto& attribute = metadata.schema[i - kColumnAttributeBase];
        expectedRaw = node.count * attribute.components * scalar_size(attribute.type);
      }
      require(column.raw == expectedRaw && column.stored != 0 && column.offset == position &&
                  column.stored <= header.idIndexOffset - position,
              "Invalid column descriptor");
      require((column.codec == kCodecRaw && column.stored == column.raw) ||
                  (column.codec == kCodecLz4 && column.stored < column.raw),
              "Invalid column codec");
#ifndef QORALIS_NPCF_HAVE_LZ4
      require(column.codec != kCodecLz4, "NPCF column requires unsupported LZ4 codec");
#endif
      position += column.stored;
      columns.push_back(column);
    }
    require(position <= header.idIndexOffset, "Column payload exceeds file bounds");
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
      require(decoded == static_cast<int>(column.raw), "Invalid LZ4 column");
#else
      (void)destination;
      throw std::runtime_error("LZ4 decompression is not available");
#endif
    }
    require(checksum(destination, column.raw) == column.hash, "Column checksum mismatch");
  }

  model::PointBlock read_block(const DiskNode& node, const std::vector<DiskColumn>& table) const {
    const auto count = static_cast<std::size_t>(node.count);
    model::PointBlockBuilder builder(metadata.schema, count);
    std::vector<std::byte> raw;
    for (std::size_t i = 0; i < table.size(); ++i) {
      const auto& column = table[i];
      raw.resize(column.raw);
      decompress(column, raw.data());
      if (i == kColumnPointId) {
        auto& ids = builder.ids();
        for (std::size_t j = 0; j < count; ++j) ids[j] = get_u64(raw.data() + j * 8);
      } else if (i <= kColumnPositionZ) {
        const std::size_t axis = i - kColumnPositionX;
        auto destination = builder.positions().component(axis);
        for (std::size_t j = 0; j < count; ++j) destination[j] = get_i32(raw.data() + j * 4);
      } else {
        const std::size_t attributeIndex = i - kColumnAttributeBase;
        const auto& attribute = metadata.schema[attributeIndex];
        const std::size_t elementSize = scalar_size(attribute.type);
        auto& destination = builder.attribute(attributeIndex);
        for (std::size_t component = 0; component < attribute.components; ++component) {
          auto span = destination.component_bytes(component);
          std::memcpy(span.data(), raw.data() + component * count * elementSize, count * elementSize);
        }
      }
    }
    return builder.build();
  }

  std::vector<std::uint64_t> index_page(std::uint64_t page) const {
    require(page < ceil_div(header.pointCount, kIndexPagePoints), "Index page outside dataset");
    const std::uint64_t count = std::min<std::uint64_t>(kIndexPagePoints, header.pointCount - page * kIndexPagePoints);
    const std::uint64_t offset = header.idIndexOffset + page * index_page_bytes();
    std::array<std::byte, 4> hashBytes{};
    read(offset + count * sizeof(std::uint64_t), hashBytes.data(), hashBytes.size());
    std::vector<std::byte> bytes(static_cast<std::size_t>(count) * sizeof(std::uint64_t));
    read(offset, bytes.data(), bytes.size());
    require(get_u32(hashBytes.data()) == checksum(bytes), "NPCF index page checksum mismatch");
    std::vector<std::uint64_t> rows(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < rows.size(); ++i) {
      rows[i] = get_u64(bytes.data() + i * 8);
      require(rows[i] < header.pointCount, "Invalid row in ID index");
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
    require(checksum(raw) == node.payloadHash, "NPCF preview checksum mismatch");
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
  const auto table = impl_->columns(node);
  const auto block = impl_->read_block(node, table);
  std::vector<DisplaySample> samples(block.size());
  for (std::size_t i = 0; i < samples.size(); ++i)
    samples[i] = sample_from_block(impl_->metadata.schema, impl_->previewSource, block, i,
                                   impl_->header.previewColorShift);
  return samples;
}

std::vector<model::PointId> Dataset::displayIds(NodeId id) const {
  const auto node = impl_->get(id);
  if (node.level != 0) {
    const std::size_t offset = node.offset + static_cast<std::size_t>(node.displayCount) * kDisplaySampleBytes;
    const std::size_t bytes = static_cast<std::size_t>(node.displayCount) * sizeof(model::PointId);
    std::vector<std::byte> raw(bytes);
    impl_->read(offset, raw.data(), raw.size());
    require(checksum(raw) == node.idHash, "NPCF preview ID checksum mismatch");
    std::vector<model::PointId> ids(static_cast<std::size_t>(node.displayCount));
    for (std::size_t i = 0; i < ids.size(); ++i) ids[i] = get_u64(raw.data() + i * 8);
    for (const auto point : ids) require(point < impl_->header.pointCount, "Invalid display point ID");
    return ids;
  }
  const auto table = impl_->columns(node);
  const auto block = impl_->read_block(node, table);
  for (const auto point : block.ids()) require(point < impl_->header.pointCount, "Invalid display point ID");
  return block.ids();
}

model::PointBlock Dataset::readBlock(std::uint64_t block) const {
  const auto node = impl_->get(block);
  return impl_->read_block(node, impl_->columns(node));
}

model::AttributeColumn Dataset::readColumn(std::uint64_t block, std::size_t attributeIndex) const {
  if (attributeIndex >= impl_->metadata.schema.size()) throw std::out_of_range("Attribute index outside schema");
  const auto node = impl_->get(block);
  if (node.level != 0) throw std::out_of_range("Expected a full-resolution block");
  const auto table = impl_->columns(node);
  const auto& column = table[kColumnAttributeBase + attributeIndex];
  const auto& attribute = impl_->metadata.schema[attributeIndex];
  const std::size_t count = static_cast<std::size_t>(node.count);
  const std::size_t elementSize = scalar_size(attribute.type);
  std::vector<std::byte> raw(column.raw);
  impl_->decompress(column, raw.data());
  model::AttributeColumn result(attribute, count);
  for (std::size_t component = 0; component < attribute.components; ++component) {
    auto destination = result.component_bytes(component);
    std::memcpy(destination.data(), raw.data() + component * count * elementSize, count * elementSize);
  }
  return result;
}

Location Dataset::locate(model::PointId id) const {
  if (id >= impl_->header.pointCount) throw std::out_of_range("Point outside dataset");
  const auto page = impl_->index_page(id / kIndexPagePoints);
  const auto row = page[static_cast<std::size_t>(id % kIndexPagePoints)];
  return {row / impl_->header.blockPoints, static_cast<std::uint32_t>(row % impl_->header.blockPoints)};
}

PointRecord Dataset::readPoint(model::PointId id) const {
  const auto location = locate(id);
  const auto block = readBlock(location.block);
  if (location.row >= block.size()) throw std::out_of_range("Invalid point location");
  require(block.ids()[location.row] == id, "Point ID index does not match block");
  PointRecord record;
  record.id = id;
  record.position = block.positions().point(location.row);
  record.attributes.resize(attribute_bytes(impl_->metadata.schema));
  std::size_t offset = 0;
  for (std::size_t i = 0; i < impl_->metadata.schema.size(); ++i) {
    const auto& attribute = impl_->metadata.schema[i];
    const std::size_t elementSize = scalar_size(attribute.type);
    const auto& column = block.attribute(i);
    for (std::size_t component = 0; component < attribute.components; ++component) {
      auto source = column.component_bytes(component);
      std::memcpy(record.attributes.data() + offset + component * elementSize,
                  source.data() + location.row * elementSize, elementSize);
    }
    offset += elementSize * attribute.components;
  }
  return record;
}

void Dataset::verify() const {
  const auto& state = *impl_;
  const auto& header = state.header;
  if (header.nodeCount == 0) {
    require(header.pointCount == 0, "Empty dataset has points");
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
      require(active.back().next == node.displayCount, "Incomplete preview");
      active.pop_back();
    } else {
      const auto block = state.read_block(node, state.columns(node));
      require(block.size() == node.count, "Block point count mismatch");
      require(!block.empty(), "Empty leaf block");
      lo = hi = block.positions().point(0);
      for (std::size_t i = 0; i < block.size(); ++i) {
        const auto point = block.ids()[i];
        require(point < header.pointCount, "Invalid point ID");
        pairs += fingerprint(point, node.firstRow + i);
        extend_bounds(lo, hi, block.positions().point(i));
      }
      totalPoints += block.size();
      for (auto& preview : active) {
        const auto& parent = preview.node;
        while (preview.next < parent.displayCount) {
          const auto row = parent.firstRow +
                           (2 * preview.next + 1) * parent.count / (2 * parent.displayCount);
          if (row >= node.firstRow + node.count) break;
          const auto index = static_cast<std::size_t>(row - node.firstRow);
          const auto sample = sample_from_block(state.metadata.schema, state.previewSource, block, index,
                                                header.previewColorShift);
          require(preview.ids[preview.next] == block.ids()[index] &&
                      sample == preview.samples[preview.next],
                  "Preview does not match source point");
          ++preview.next;
        }
      }
    }
    require(lo == node.lo && hi == node.hi, "Node bounds do not match points");
    return node;
  };

  traverse(traverse, header.nodeCount - 1);
  require(totalPoints == header.pointCount, "Dataset point count mismatch");
  model::PointId id = 0;
  for (std::uint64_t page = 0; id < header.pointCount; ++page) {
    for (const auto row : state.index_page(page)) {
      pairs -= fingerprint(id++, row);
    }
  }
  require(pairs == 0, "Point ID index mismatch");
}

}  // namespace qoralis::npcf
