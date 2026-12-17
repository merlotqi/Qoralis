#include "qoralis/npcf/writer.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "qoralis/npcf/dataset.hpp"
#include "qoralis/npcf/detail/format_internal.hpp"
#include "qoralis/npcf/detail/sorter.hpp"

#ifdef QORALIS_NPCF_HAVE_LZ4
#include <lz4.h>
#endif

#ifdef _WIN32
#include <windows.h>
#endif

namespace qoralis::npcf {
using namespace detail;
namespace fs = std::filesystem;
namespace {

std::array<std::byte, 16> new_uuid() {
  std::random_device generator;
  std::array<std::byte, 16> uuid{};
  for (auto& byte : uuid) byte = static_cast<std::byte>(generator() & 0xff);
  uuid[6] = static_cast<std::byte>((std::to_integer<std::uint8_t>(uuid[6]) & 0x0f) | 0x40);
  uuid[8] = static_cast<std::byte>((std::to_integer<std::uint8_t>(uuid[8]) & 0x3f) | 0x80);
  return uuid;
}

struct Workspace {
  fs::path target;
  fs::path dir;

  Workspace(const fs::path& output, bool overwrite) : target(fs::absolute(output)) {
    require(!output.filename().empty(), "Missing output name", core::ErrorCode::InvalidArgument);
    std::error_code error;
    const bool exists = fs::exists(target, error);
    require(!exists || (overwrite && fs::is_regular_file(target)),
            "Output already exists (use overwrite to replace it)", core::ErrorCode::InvalidState);
    dir = target;
    dir += ".tmp.";
    for (const auto byte : new_uuid()) dir += "0123456789abcdef"[std::to_integer<unsigned>(byte) & 15];
    require(fs::create_directory(dir), "Cannot create NPCF workspace", core::ErrorCode::IoError);
  }

  ~Workspace() {
    std::error_code error;
    fs::remove_all(dir, error);
  }

  [[nodiscard]] fs::path file() const { return dir / "output.npcf"; }

  void publish(bool overwrite) const {
#ifdef _WIN32
    if (!MoveFileExW(file().c_str(), target.c_str(),
                     MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0)))
      throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                              "Cannot publish NPCF file");
#else
    if (overwrite)
      fs::rename(file(), target);
    else
      fs::create_hard_link(file(), target);
#endif
  }
};

class Output {
 public:
  explicit Output(const fs::path& path) : out_(path, std::ios::binary) {
    require(out_.good(), "Cannot create NPCF output", core::ErrorCode::IoError);
  }

  [[nodiscard]] std::uint64_t tell() const noexcept { return position_; }

  void seek(std::uint64_t offset) {
    if (offset == position_) return;
    out_.seekp(static_cast<std::streamoff>(offset));
    require(out_.good(), "Cannot seek NPCF output", core::ErrorCode::IoError);
    position_ = offset;
  }

  void write(const void* bytes, std::size_t length) {
    if (length == 0) return;
    out_.write(static_cast<const char*>(bytes), static_cast<std::streamsize>(length));
    require(out_.good(), "NPCF write failed (check available disk space)", core::ErrorCode::IoError);
    position_ += length;
  }

  void write(std::span<const std::byte> bytes) { write(bytes.data(), bytes.size()); }

  void close() {
    out_.close();
    require(out_.good(), "Cannot close NPCF output", core::ErrorCode::IoError);
  }

 private:
  std::ofstream out_;
  std::uint64_t position_ = 0;
};

// Partition the inverse permutation on disk by original ID. Only one bucket's
// pending entries live in RAM at a time. Temporary bucket storage is private to
// the conversion process and is not part of the format.
class IndexBuilder {
  static constexpr std::uint64_t bucketSize = 1ULL << 20;

  struct Pair {
    std::uint32_t slot;
    std::uint32_t low;
    std::uint32_t high;
  };

  struct Bucket {
    std::vector<Pair> pending;
    std::uint64_t written = 0;
  };

  std::vector<Bucket> buckets_;
  std::fstream scratch_;
  std::uint64_t count_;
  std::uint64_t batch_ = 1;

  void flush(std::uint64_t index) {
    auto& bucket = buckets_[index];
    if (bucket.pending.empty()) return;
    const auto position = (index * bucketSize + bucket.written) * sizeof(Pair);
    scratch_.seekp(static_cast<std::streamoff>(position));
    scratch_.write(reinterpret_cast<const char*>(bucket.pending.data()),
                   static_cast<std::streamsize>(bucket.pending.size() * sizeof(Pair)));
    require(scratch_.good(), "Cannot write temporary ID index", core::ErrorCode::IoError);
    bucket.written += bucket.pending.size();
    bucket.pending.clear();
  }

 public:
  IndexBuilder(const fs::path& directory, std::uint64_t count)
      : buckets_(ceil_div(count, bucketSize)), count_(count) {
    if (count_ == 0) return;
    batch_ = std::clamp<std::uint64_t>((32ULL << 20) / sizeof(Pair) / buckets_.size(), 1, 8192);
    for (auto& bucket : buckets_) bucket.pending.reserve(static_cast<std::size_t>(batch_));
    scratch_.open(directory / "index",
                  std::ios::binary | std::ios::trunc | std::ios::in | std::ios::out);
    require(scratch_.good(), "Cannot create temporary ID index", core::ErrorCode::IoError);
  }

  void add(model::PointId id, std::uint64_t row) {
    require(id < count_, "Invalid ID in sorting run", core::ErrorCode::InternalError);
    const std::uint64_t index = id / bucketSize;
    auto& bucket = buckets_[index];
    bucket.pending.push_back({static_cast<std::uint32_t>(id % bucketSize), static_cast<std::uint32_t>(row),
                              static_cast<std::uint32_t>(row >> 32)});
    if (bucket.pending.size() == batch_) flush(index);
  }

  void finish(Output& output) {
    for (std::uint64_t i = 0; i < buckets_.size(); ++i) {
      flush(i);
      std::vector<Pair>{}.swap(buckets_[i].pending);
    }
    if (count_ == 0) return;
    scratch_.seekg(0);
    std::vector<std::uint64_t> rows;
    std::vector<Pair> pairs(16384);
    for (std::uint64_t start = 0; start < count_; start += bucketSize) {
      const auto n = std::min<std::uint64_t>(bucketSize, count_ - start);
      require(buckets_[start / bucketSize].written == n, "Incomplete ID index", core::ErrorCode::InternalError);
      scratch_.seekg(static_cast<std::streamoff>(start * sizeof(Pair)));
      require(scratch_.good(), "Cannot seek temporary ID index", core::ErrorCode::IoError);
      rows.assign(static_cast<std::size_t>(n), count_);
      for (std::uint64_t i = 0; i < n; i += pairs.size()) {
        const auto batch = std::min<std::uint64_t>(n - i, pairs.size());
        scratch_.read(reinterpret_cast<char*>(pairs.data()),
                      static_cast<std::streamsize>(batch * sizeof(Pair)));
        require(scratch_.good(), "Cannot read temporary ID index", core::ErrorCode::IoError);
        for (std::size_t j = 0; j < batch; ++j) {
          const auto& pair = pairs[j];
          require(pair.slot < n && rows[pair.slot] == count_, "Duplicate ID in sorting run",
                  core::ErrorCode::InternalError);
          rows[pair.slot] = (static_cast<std::uint64_t>(pair.high) << 32) | pair.low;
        }
      }
      for (std::uint64_t i = 0; i < n; i += kIndexPagePoints) {
        const auto pageCount = std::min<std::uint64_t>(n - i, kIndexPagePoints);
        std::vector<std::byte> page(static_cast<std::size_t>(pageCount) * sizeof(std::uint64_t));
        for (std::uint64_t j = 0; j < pageCount; ++j)
          put_u64(page.data() + j * 8, rows[static_cast<std::size_t>(i + j)]);
        output.write(page);
        std::array<std::byte, 4> hash{};
        put_u32(hash.data(), checksum(page));
        output.write(hash);
      }
    }
  }
};

void store_sample(std::byte* destination, const DisplaySample& sample) {
  put_i32(destination + 0, sample.position[0]);
  put_i32(destination + 4, sample.position[1]);
  put_i32(destination + 8, sample.position[2]);
  put_u8(destination + 12, sample.red);
  put_u8(destination + 13, sample.green);
  put_u8(destination + 14, sample.blue);
  put_u8(destination + 15, sample.classification);
}

void extend_bounds(model::Position3i& lo, model::Position3i& hi, const model::Position3i& position) {
  for (std::size_t k = 0; k < 3; ++k) {
    if (position[k] < lo[k]) lo[k] = position[k];
    if (position[k] > hi[k]) hi[k] = position[k];
  }
}

struct PreviewState {
  DiskNode node;
  std::vector<DisplaySample> samples;
  std::vector<model::PointId> ids;
};

class Encoder {
 public:
  Encoder(Header& header, const model::AttributeSchema& schema, const std::vector<std::byte>& schemaBytes,
          const WriteOptions& options, const Workspace& workspace)
      : header_(header),
        schema_(schema),
        options_(options),
        out_(workspace.file()),
        index_(workspace.dir, header.pointCount),
        tree_(build_tree(header.pointCount, header.blockPoints)),
        levels_(tree_.size()),
        previewSource_(preview_source(schema)),
        attrBytes_(attribute_payload_bytes(schema)),
        rowStride_(kRowAttributesOffset + attrBytes_),
        schemaBytes_(schemaBytes) {
    attrOffsets_.resize(schema.size());
    std::size_t offset = 0;
    for (std::size_t i = 0; i < schema.size(); ++i) {
      attrOffsets_[i] = offset;
      offset += scalar_size(schema[i].type) * schema[i].components;
    }
    blockRows_.reserve(static_cast<std::size_t>(header.blockPoints) * rowStride_);
  }

  void encode(Sorter& sorter) {
    std::array<std::byte, kHeaderBytes> placeholder{};
    out_.seek(0);
    out_.write(placeholder);
    out_.seek(kHeaderBytes);
    out_.write(schemaBytes_);
    out_.seek(header_.dataOffset);
    sorter.drain([&](const std::byte* row) {
      const auto offset = blockRows_.size();
      blockRows_.resize(offset + rowStride_);
      std::memcpy(blockRows_.data() + offset, row, rowStride_);
      ++row_;
      if (row_ == header_.pointCount || row_ % header_.blockPoints == 0) flush();
    });
    require(row_ == header_.pointCount && leaf_ == header_.blockCount, "Incomplete merge",
            core::ErrorCode::InternalError);
    header_.idIndexOffset = out_.tell();
    index_.finish(out_);
    header_.fileBytes = out_.tell();
    header_.extensionsOffset = 0;
    header_.extensionsBytes = 0;
    const auto bytes = serialize_header(header_);
    out_.seek(0);
    out_.write(bytes.data(), bytes.size());
    out_.close();
  }

 private:
  void write_node(NodeId id, const DiskNode& node) {
    const auto tail = out_.tell();
    const auto bytes = serialize_node(node);
    out_.seek(node_offset(header_, id));
    out_.write(bytes.data(), bytes.size());
    out_.seek(tail);
  }

  void write_columns(DiskNode& node) {
    const auto count = static_cast<std::size_t>(node.count);
    const auto blockStart = out_.tell();
    const std::size_t columnCount = static_cast<std::size_t>(kColumnAttributeBase) + schema_.size();
    const std::uint64_t tableBytes = columnCount * kColumnDescriptorBytes;
    out_.seek(blockStart + tableBytes);
    columns_.clear();
    columns_.reserve(columnCount);
    for (std::size_t columnIndex = 0; columnIndex < columnCount; ++columnIndex) {
      const auto field = static_cast<std::uint16_t>(columnIndex);
      build_raw_column(static_cast<std::uint16_t>(columnIndex), count);
      DiskColumn column;
      column.field = field;
      column.raw = static_cast<std::uint32_t>(raw_.size());
      column.hash = checksum(raw_);
      bool compressed = false;
#ifdef QORALIS_NPCF_HAVE_LZ4
      if (options_.compress && raw_.size() > 16 && raw_.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        packed_.resize(raw_.size() - 1);
        const int stored = LZ4_compress_default(reinterpret_cast<const char*>(raw_.data()),
                                                reinterpret_cast<char*>(packed_.data()),
                                                static_cast<int>(raw_.size()),
                                                static_cast<int>(raw_.size() - 1));
        if (stored > 0 && static_cast<std::size_t>(stored) < raw_.size()) {
          column.codec = kCodecLz4;
          column.stored = static_cast<std::uint32_t>(stored);
          compressed = true;
        }
      }
#endif
      if (!compressed) {
        column.codec = kCodecRaw;
        column.stored = column.raw;
      }
      column.offset = out_.tell();
      out_.write(compressed ? static_cast<const void*>(packed_.data()) : static_cast<const void*>(raw_.data()),
                 column.stored);
      columns_.push_back(column);
    }
    const auto tail = out_.tell();
    std::vector<std::byte> table(static_cast<std::size_t>(tableBytes));
    for (std::size_t i = 0; i < columns_.size(); ++i) {
      const auto descriptor = serialize_column(columns_[i]);
      std::memcpy(table.data() + i * kColumnDescriptorBytes, descriptor.data(), descriptor.size());
    }
    out_.seek(blockStart);
    out_.write(table);
    out_.seek(tail);
    node.offset = blockStart;
    node.payloadHash = checksum(table);
  }

  void build_raw_column(std::uint16_t field, std::size_t count) {
    const auto* rows = blockRows_.data();
    if (field == kColumnPointId) {
      raw_.resize(count * sizeof(model::PointId));
      for (std::size_t i = 0; i < count; ++i) {
        model::PointId id = 0;
        std::memcpy(&id, rows + i * rowStride_ + kRowIdOffset, sizeof(id));
        put_u64(raw_.data() + i * 8, id);
      }
      return;
    }
    if (field >= kColumnPositionX && field <= kColumnPositionZ) {
      const std::size_t axis = field - kColumnPositionX;
      raw_.resize(count * 4);
      for (std::size_t i = 0; i < count; ++i) {
        std::int32_t value = 0;
        std::memcpy(&value, rows + i * rowStride_ + kRowPositionOffset + axis * 4, 4);
        put_i32(raw_.data() + i * 4, value);
      }
      return;
    }
    const std::size_t attributeIndex = field - kColumnAttributeBase;
    const auto& attribute = schema_[attributeIndex];
    const std::size_t elementSize = scalar_size(attribute.type);
    const std::size_t components = attribute.components;
    raw_.resize(count * components * elementSize);
    const auto attributeOffset = attrOffsets_[attributeIndex];
    for (std::size_t component = 0; component < components; ++component) {
      for (std::size_t i = 0; i < count; ++i) {
        const auto* source = rows + i * rowStride_ + kRowAttributesOffset + attributeOffset +
                             component * elementSize;
        auto* destination = raw_.data() + (component * count + i) * elementSize;
        std::memcpy(destination, source, elementSize);
      }
    }
  }

  void write_preview(NodeId id, PreviewState& preview, bool root) {
    const auto count = preview.node.displayCount;
    require(preview.samples.size() == count && preview.ids.size() == count, "Incomplete preview cache",
            core::ErrorCode::InternalError);
    std::vector<std::byte> sampleBytes(static_cast<std::size_t>(count) * kDisplaySampleBytes);
    for (std::size_t i = 0; i < count; ++i) store_sample(sampleBytes.data() + i * kDisplaySampleBytes,
                                                         preview.samples[i]);
    std::vector<std::byte> idBytes(static_cast<std::size_t>(count) * sizeof(model::PointId));
    for (std::size_t i = 0; i < count; ++i) put_u64(idBytes.data() + i * 8, preview.ids[i]);

    const auto tail = out_.tell();
    const auto target = root ? header_.rootPreviewOffset : tail;
    out_.seek(target);
    out_.write(sampleBytes);
    out_.write(idBytes);
    if (root) out_.seek(tail);
    preview.node.offset = target;
    preview.node.payloadHash = checksum(sampleBytes);
    preview.node.idHash = checksum(idBytes);
    write_node(id, preview.node);
  }

  void preview(const DiskNode& leafNode) {
    const auto end = leafNode.firstRow + leafNode.count;
    for (std::size_t level = 1; level < tree_.size(); ++level) {
      const auto span = tree_[level].span;
      const NodeId id = tree_[level].first + leafNode.firstRow / span;
      auto& state = levels_[level];
      if (leafNode.firstRow % span == 0) {
        state.node = shape_node(header_, tree_, id);
        state.node.lo = leafNode.lo;
        state.node.hi = leafNode.hi;
        state.samples.clear();
        state.ids.clear();
        state.samples.reserve(state.node.displayCount);
        state.ids.reserve(state.node.displayCount);
      }
      extend_bounds(state.node.lo, state.node.hi, leafNode.lo);
      extend_bounds(state.node.lo, state.node.hi, leafNode.hi);
      while (state.samples.size() < state.node.displayCount) {
        const auto position = state.node.firstRow +
                              (2 * state.samples.size() + 1) * state.node.count / (2 * state.node.displayCount);
        if (position >= end) break;
        require(position >= leafNode.firstRow && position < leafNode.firstRow + leafNode.count,
                "Preview position outside leaf", core::ErrorCode::InternalError);
        const auto* row = blockRows_.data() + (position - leafNode.firstRow) * rowStride_;
        model::Position3i pointPosition{};
        std::memcpy(pointPosition.data(), row + kRowPositionOffset, sizeof(pointPosition));
        model::PointId pointId = 0;
        std::memcpy(&pointId, row + kRowIdOffset, sizeof(pointId));
        state.samples.push_back(
            sample_from_attributes(previewSource_, row + kRowAttributesOffset, pointPosition,
                                   header_.previewColorShift));
        state.ids.push_back(pointId);
      }
      if (end == state.node.firstRow + state.node.count) {
        require(state.samples.size() == state.node.displayCount, "Internal preview count mismatch",
                core::ErrorCode::InternalError);
        const bool root = id == header_.nodeCount - 1;
        write_preview(id, state, root);
      }
    }
  }

  void flush() {
    DiskNode node = shape_node(header_, tree_, leaf_);
    require(blockRows_.size() == node.count * rowStride_, "Internal block size mismatch",
            core::ErrorCode::InternalError);
    for (std::size_t i = 0; i < node.count; ++i) {
      const auto* row = blockRows_.data() + i * rowStride_;
      model::Position3i position{};
      std::memcpy(position.data(), row + kRowPositionOffset, sizeof(position));
      if (i == 0) {
        node.lo = position;
        node.hi = position;
      } else {
        extend_bounds(node.lo, node.hi, position);
      }
      model::PointId id = 0;
      std::memcpy(&id, row + kRowIdOffset, sizeof(id));
      index_.add(id, node.firstRow + i);
    }
    write_columns(node);
    write_node(leaf_, node);
    preview(node);
    blockRows_.clear();
    ++leaf_;
  }

  Header& header_;
  const model::AttributeSchema& schema_;
  const WriteOptions& options_;
  Output out_;
  IndexBuilder index_;
  Tree tree_;
  std::vector<PreviewState> levels_;
  PreviewSource previewSource_;
  std::size_t attrBytes_;
  std::size_t rowStride_;
  const std::vector<std::byte>& schemaBytes_;
  std::vector<std::size_t> attrOffsets_;
  std::vector<std::byte> blockRows_;
  std::uint64_t row_ = 0;
  NodeId leaf_ = 0;
  std::vector<DiskColumn> columns_;
  std::vector<std::byte> raw_;
  std::vector<std::byte> packed_;
};

}  // namespace

struct Writer::Impl {
  Workspace workspace;
  WriteOptions options;
  Header header;
  model::AttributeSchema schema;
  std::vector<std::byte> schemaBytes;
  std::size_t attrBytes = 0;
  std::size_t rowStride = 0;
  PreviewSource preview;
  std::vector<std::byte> row;
  std::unique_ptr<Sorter> sorter;
  bool sealed = false;

  Impl(const fs::path& output, model::GridEncoding grid, model::AttributeSchema inputSchema,
       WriteOptions inputOptions)
      : workspace(output, inputOptions.overwrite),
        options(std::move(inputOptions)),
        schema(std::move(inputSchema)) {
    validate_grid(grid);
    validate_schema_for_npcf(schema);
    validate_block_points(options.blockPoints, schema);
    schemaBytes = serialize_schema(schema);
    header.uuid = new_uuid();
    header.grid = grid;
    header.blockPoints = options.blockPoints;
    header.flags = 0;
    header.schemaOffset = kHeaderBytes;
    header.schemaBytes = static_cast<std::uint32_t>(schemaBytes.size());
    header.schemaHash = checksum(schemaBytes);
    header.previewColorShift = 0;
    attrBytes = attribute_payload_bytes(schema);
    rowStride = kRowAttributesOffset + attrBytes;
    preview = preview_source(schema);
    row.resize(rowStride);
    sorter = std::make_unique<Sorter>(workspace.dir, rowStride, options.sortMemoryMiB);
  }
};

Writer::Writer(const fs::path& output, model::GridEncoding grid, model::AttributeSchema schema,
               WriteOptions options)
    : impl_(std::make_unique<Impl>(output, grid, std::move(schema), std::move(options))) {}

Writer::~Writer() = default;

model::PointId Writer::append(const model::Position3i& position, std::span<const std::byte> attributes) {
  auto& state = *impl_;
  require(!state.sealed, "Writer is closed", core::ErrorCode::InvalidState);
  require(attributes.size() == state.attrBytes, "Attribute payload width mismatch",
          core::ErrorCode::InvalidArgument);
  require(state.header.pointCount < kMaxPoints, "Too many points", core::ErrorCode::OutOfRange);
  const model::PointId id = state.header.pointCount;
  std::memcpy(state.row.data() + kRowIdOffset, &id, sizeof(id));
  std::memcpy(state.row.data() + kRowPositionOffset, position.data(), sizeof(position));
  if (state.attrBytes) std::memcpy(state.row.data() + kRowAttributesOffset, attributes.data(), state.attrBytes);
  if (state.preview.hasColor && state.preview.color16) {
    const auto* bytes = attributes.data() + state.preview.colorOffset;
    const auto red = get_u16(bytes);
    const auto green = get_u16(bytes + 2);
    const auto blue = get_u16(bytes + 4);
    if (red > 255 || green > 255 || blue > 255) state.header.previewColorShift = 8;
  }
  try {
    state.sorter->add(state.row, position);
  } catch (...) {
    state.sealed = true;
    throw;
  }
  if (state.header.pointCount == 0) {
    state.header.lo = position;
    state.header.hi = position;
  } else {
    extend_bounds(state.header.lo, state.header.hi, position);
  }
  ++state.header.pointCount;
  return id;
}

Metadata Writer::finish() {
  auto& state = *impl_;
  require(!state.sealed, "Writer is closed", core::ErrorCode::InvalidState);
  state.sealed = true;
  if (state.header.pointCount == 0) {
    state.header.lo = {};
    state.header.hi = {};
  }
  const auto tree = build_tree(state.header.pointCount, state.header.blockPoints);
  set_layout(state.header, tree);
  {
    Encoder encoder(state.header, state.schema, state.schemaBytes, state.options, state.workspace);
    encoder.encode(*state.sorter);
  }
  auto metadata = Dataset::open(state.workspace.file()).metadata();
  state.workspace.publish(state.options.overwrite);
  return metadata;
}

}  // namespace qoralis::npcf
