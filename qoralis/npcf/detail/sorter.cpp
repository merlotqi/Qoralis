#include "sorter.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>
#include <queue>
#include <utility>
#include <vector>

namespace qoralis::npcf::detail {
namespace {
constexpr std::size_t kMergeWidth = 64;
constexpr std::size_t kBufferBytes = 256 * 1024;

// Interleave 21 bits of one axis into a 63-bit Morton word.
std::uint64_t spread(std::uint64_t x) {
  x &= 0x1fffff;
  x = (x | (x << 32)) & 0x1f00000000ffffULL;
  x = (x | (x << 16)) & 0x1f0000ff0000ffULL;
  x = (x | (x << 8)) & 0x100f00f00f00f00fULL;
  x = (x | (x << 4)) & 0x10c30c30c30c30c3ULL;
  return (x | (x << 2)) & 0x1249249249249249ULL;
}

struct Key {
  std::uint64_t high = 0;
  std::uint64_t low = 0;
  std::uint32_t slot = 0;

  auto operator<=>(const Key&) const = default;
};

Key morton(const model::Position3i& position, std::uint32_t slot) {
  const auto x = static_cast<std::uint32_t>(position[0]) ^ 0x80000000U;
  const auto y = static_cast<std::uint32_t>(position[1]) ^ 0x80000000U;
  const auto z = static_cast<std::uint32_t>(position[2]) ^ 0x80000000U;
  return {spread(x >> 11) | (spread(y >> 11) << 1) | (spread(z >> 11) << 2),
          spread(x & 2047) | (spread(y & 2047) << 1) | (spread(z & 2047) << 2), slot};
}

struct Run {
  std::filesystem::path file;
  std::uint64_t count = 0;
};

class RunOutput {
 public:
  RunOutput(const Run& run, std::size_t stride) : out_(run.file, std::ios::binary), stride_(stride), buffer_(kBufferBytes) {
    require_io(out_.good(), "Cannot create sorting run");
  }

  void write(const std::byte* row) {
    if (used_ + stride_ > buffer_.size()) flush();
    std::memcpy(buffer_.data() + used_, row, stride_);
    used_ += stride_;
  }

  void finish() {
    flush();
    out_.close();
    require_io(out_.good(), "Cannot finish sorting run");
  }

 private:
  void flush() {
    out_.write(reinterpret_cast<const char*>(buffer_.data()), static_cast<std::streamsize>(used_));
    require_io(out_.good(), "Cannot write sorting run (check available disk space)");
    used_ = 0;
  }

  std::ofstream out_;
  std::size_t stride_;
  std::vector<std::byte> buffer_;
  std::size_t used_ = 0;
};

class RunInput {
 public:
  RunInput(const Run& run, std::size_t stride)
      : in_(run.file, std::ios::binary), stride_(stride), buffer_(kBufferBytes), remaining_(run.count) {
    require_io(in_.good(), "Cannot open sorting run");
  }

  const std::byte* next() {
    if (remaining_ == 0) return nullptr;
    if (pos_ == used_) {
      pos_ = 0;
      used_ = static_cast<std::size_t>(std::min<std::uint64_t>(remaining_, buffer_.size() / stride_)) * stride_;
      in_.read(reinterpret_cast<char*>(buffer_.data()), static_cast<std::streamsize>(used_));
      require_io(in_.good(), "Short read in sorting run");
    }
    --remaining_;
    pos_ += stride_;
    return buffer_.data() + pos_ - stride_;
  }

 private:
  std::ifstream in_;
  std::size_t stride_;
  std::vector<std::byte> buffer_;
  std::size_t pos_ = 0;
  std::size_t used_ = 0;
  std::uint64_t remaining_;
};

template <typename Emit>
void merge(std::span<const Run> group, std::size_t stride, Emit emit) {
  std::vector<RunInput> files;
  files.reserve(group.size());
  std::vector<const std::byte*> heads(group.size(), nullptr);
  std::priority_queue<Key, std::vector<Key>, std::greater<>> heap;
  const auto advance = [&](std::uint32_t index) {
    if (const auto* row = files[index].next()) {
      heads[index] = row;
      model::Position3i position;
      std::memcpy(position.data(), row + kRowPositionOffset, sizeof(position));
      heap.push(morton(position, index));
    }
  };
  for (std::uint32_t i = 0; i < group.size(); ++i) {
    files.emplace_back(group[i], stride);
    advance(i);
  }
  while (!heap.empty()) {
    const auto slot = heap.top().slot;
    heap.pop();
    emit(heads[slot]);
    advance(slot);
  }
}
}  // namespace

struct Sorter::Impl {
  const std::filesystem::path directory;
  const std::size_t stride;
  const std::size_t capacity;
  std::vector<std::byte> rows;
  std::vector<Key> order;
  std::vector<Run> runs;
  std::uint64_t serial = 0;
  std::uint64_t total = 0;

  Impl(const std::filesystem::path& dir, std::size_t rowBytes, std::uint32_t memoryMiB)
      : directory(dir),
        stride(rowBytes),
        capacity((static_cast<std::uint64_t>(memoryMiB) << 20) / (stride + sizeof(Key))) {
    require(memoryMiB >= 1 && memoryMiB <= 16384, "Sorting memory must be between 1 and 16384 MiB");
    require(capacity >= 1, "Sorting memory is too small for one point record");
    rows.reserve(capacity * stride);
    order.reserve(capacity);
  }

  Run create(std::uint64_t count) { return {directory / ("run-" + std::to_string(serial++)), count}; }

  void sort() { std::sort(order.begin(), order.end()); }

  void spill() {
    sort();
    runs.push_back(create(order.size()));
    RunOutput output(runs.back(), stride);
    for (const auto& key : order) output.write(rows.data() + key.slot * stride);
    output.finish();
    rows.clear();
    order.clear();
  }

  void reduce_runs() {
    while (runs.size() > kMergeWidth) {
      std::vector<Run> next;
      for (std::size_t i = 0; i < runs.size(); i += kMergeWidth) {
        const auto group = std::span<const Run>(runs).subspan(i, std::min(kMergeWidth, runs.size() - i));
        if (group.size() == 1) {
          next.push_back(group[0]);
          continue;
        }
        std::uint64_t count = 0;
        for (const auto& run : group) count += run.count;
        next.push_back(create(count));
        RunOutput output(next.back(), stride);
        merge(group, stride, [&](const std::byte* row) { output.write(row); });
        output.finish();
        for (const auto& run : group) std::filesystem::remove(run.file);
      }
      runs = std::move(next);
    }
  }
};

Sorter::Sorter(const std::filesystem::path& directory, std::size_t stride, std::uint32_t memoryMiB)
    : impl_(std::make_unique<Impl>(directory, stride, memoryMiB)) {}

Sorter::~Sorter() = default;

void Sorter::add(std::span<const std::byte> row, const model::Position3i& position) {
  auto& state = *impl_;
  require(row.size() == state.stride, "Sort row width mismatch");
  if (state.order.size() == state.capacity) state.spill();
  const auto offset = state.rows.size();
  state.rows.resize(offset + state.stride);
  std::memcpy(state.rows.data() + offset, row.data(), state.stride);
  state.order.push_back(morton(position, static_cast<std::uint32_t>(state.order.size())));
  ++state.total;
}

void Sorter::drain(const std::function<void(const std::byte*)>& emit) {
  auto& state = *impl_;
  if (state.runs.empty()) {
    if (!state.order.empty()) state.sort();
    for (const auto& key : state.order) emit(state.rows.data() + key.slot * state.stride);
  } else {
    if (!state.order.empty()) state.spill();
    std::vector<std::byte>{}.swap(state.rows);
    std::vector<Key>{}.swap(state.order);
    state.reduce_runs();
    merge(state.runs, state.stride, emit);
    for (const auto& run : state.runs) std::filesystem::remove(run.file);
  }
  impl_.reset();
}

}  // namespace qoralis::npcf::detail
