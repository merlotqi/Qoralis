#include <qoralis/model/attribute.hpp>
#include <qoralis/model/grid.hpp>
#include <qoralis/npcf/dataset.hpp>
#include <qoralis/npcf/writer.hpp>
#include <qoralis/runtime/block_cache.hpp>
#include <qoralis/runtime/memory_manager.hpp>
#include <qoralis/runtime/resident_block.hpp>

#include <qoralis/core/status.hpp>

#include <atomic>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace qoralis;
namespace fs = std::filesystem;

int failures = 0;

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " << #condition << '\n'; \
      ++failures;                                                                           \
    }                                                                                       \
  } while (false)

template <typename F>
bool throws_budget(F&& function) {
  try {
    function();
  } catch (const runtime::MemoryBudgetExceeded&) {
    return true;
  } catch (...) {
  }
  return false;
}

template <typename F>
bool throws_code(F&& function, core::ErrorCode expected) {
  try {
    function();
  } catch (const core::Error& error) {
    return error.code() == expected;
  } catch (...) {
  }
  return false;
}

template <typename F>
bool throws_invalid(F&& function) {
  return throws_code(std::forward<F>(function), core::ErrorCode::InvalidArgument);
}

constexpr std::size_t category_index(runtime::MemoryCategory category) {
  return static_cast<std::size_t>(category);
}

fs::path make_test_file(const fs::path& directory) {
  const auto file = directory / "runtime.npcf";
  model::GridEncoding grid;
  grid.offset = {1000.0, 2000.0, 3000.0};
  grid.scale = {0.01, 0.01, 0.01};
  model::AttributeSchema schema({
      model::Attribute{"value", model::AttributeSemantic::Custom, model::ScalarType::Int32, 1},
  });
  npcf::WriteOptions options;
  options.blockPoints = 64;
  options.sortMemoryMiB = 1;
  options.compress = false;
  options.overwrite = true;
  npcf::Writer writer(file, grid, schema, options);
  for (std::uint64_t i = 0; i < 200; ++i) {
    const model::Position3i position{static_cast<std::int32_t>((i * 7) % 100),
                                     static_cast<std::int32_t>((i * 13) % 100),
                                     static_cast<std::int32_t>(i)};
    std::array<std::byte, 4> attributes{};
    const auto value = static_cast<std::uint32_t>(i);
    for (std::size_t byte = 0; byte < 4; ++byte)
      attributes[byte] = static_cast<std::byte>((value >> (8 * byte)) & 0xff);
    const auto id = writer.append(position, attributes);
    (void)id;
  }
  (void)writer.finish();
  return file;
}

void test_memory_manager() {
  runtime::MemoryManager unlimited;
  const auto max = std::numeric_limits<std::size_t>::max();
  CHECK(unlimited.limit(runtime::MemoryCategory::DecodedBlocks) == max);
  CHECK(unlimited.can_fit(runtime::MemoryCategory::DecodedBlocks, 101));
  CHECK(unlimited.try_reserve(runtime::MemoryCategory::DecodedBlocks, 100));
  CHECK(unlimited.used(runtime::MemoryCategory::DecodedBlocks) == 100);
  CHECK(unlimited.peak(runtime::MemoryCategory::DecodedBlocks) == 100);
  CHECK(unlimited.total_used() == 100);
  CHECK(unlimited.total_limit() == max);
  CHECK(unlimited.try_reserve(runtime::MemoryCategory::DecodedBlocks, 50));
  CHECK(unlimited.used(runtime::MemoryCategory::DecodedBlocks) == 150);
  CHECK(unlimited.peak(runtime::MemoryCategory::DecodedBlocks) == 150);
  CHECK(!unlimited.try_reserve(runtime::MemoryCategory::DecodedBlocks, max));
  CHECK(unlimited.used(runtime::MemoryCategory::DecodedBlocks) == 150);
  unlimited.release(runtime::MemoryCategory::DecodedBlocks, 150);
  CHECK(unlimited.used(runtime::MemoryCategory::DecodedBlocks) == 0);
  CHECK(unlimited.peak(runtime::MemoryCategory::DecodedBlocks) == 150);

  std::array<std::size_t, runtime::kMemoryCategoryCount> limits{};
  limits.fill(max);
  limits[category_index(runtime::MemoryCategory::DecodedBlocks)] = 100;
  runtime::MemoryManager manager(limits);
  CHECK(manager.limit(runtime::MemoryCategory::DecodedBlocks) == 100);
  CHECK(manager.try_reserve(runtime::MemoryCategory::DecodedBlocks, 60));
  CHECK(!manager.try_reserve(runtime::MemoryCategory::DecodedBlocks, 50));
  CHECK(manager.can_fit(runtime::MemoryCategory::DecodedBlocks, 40));
  CHECK(!manager.can_fit(runtime::MemoryCategory::DecodedBlocks, 41));
  CHECK(throws_invalid([&] { manager.set_limit(runtime::MemoryCategory::DecodedBlocks, 50); }));
  CHECK(throws_budget([&] { manager.reserve(runtime::MemoryCategory::DecodedBlocks, 41); }));
  try {
    manager.reserve(runtime::MemoryCategory::DecodedBlocks, 41);
  } catch (const runtime::MemoryBudgetExceeded& error) {
    CHECK(error.category() == runtime::MemoryCategory::DecodedBlocks);
    CHECK(error.requested() == 41);
    CHECK(error.limit() == 100);
    CHECK(error.used() == 60);
    CHECK(std::string(error.what()).find("DecodedBlocks") != std::string::npos);
  }
  const auto snapshot = manager.snapshot();
  CHECK(snapshot.current[category_index(runtime::MemoryCategory::DecodedBlocks)] == 60);
  CHECK(snapshot.peak[category_index(runtime::MemoryCategory::DecodedBlocks)] == 60);
  CHECK(snapshot.limit[category_index(runtime::MemoryCategory::DecodedBlocks)] == 100);
  manager.release(runtime::MemoryCategory::DecodedBlocks, 60);
  CHECK(manager.used(runtime::MemoryCategory::DecodedBlocks) == 0);
  CHECK(runtime::memory_category_name(runtime::MemoryCategory::DecodedBlocks) == "DecodedBlocks");
}

void test_block_cache(const fs::path& directory) {
  const auto file = make_test_file(directory);
  const auto dataset = npcf::Dataset::open(file);
  const auto probe = dataset.readBlock(0);
  const auto expected_bytes = probe.ids().size() * sizeof(model::PointId) +
                              probe.positions().size() * 3 * sizeof(std::int32_t) +
                              probe.attribute(0).byte_size();
  const auto block_bytes = runtime::decoded_block_bytes(probe);
  CHECK(block_bytes == expected_bytes);
  CHECK(block_bytes > 0);
  CHECK(dataset.metadata().blockCount == 4);

  auto manager = std::make_shared<runtime::MemoryManager>();
  manager->set_limit(runtime::MemoryCategory::DecodedBlocks, block_bytes * 2);
  runtime::BlockCache cache(dataset, manager);

  auto first = cache.get(0);
  CHECK(first && first->block_id() == 0);
  CHECK(first->block().size() == 64);
  CHECK(cache.contains(0));
  CHECK(cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes);
  auto* raw_first = first.get();
  auto duplicate = cache.get(0);
  CHECK(duplicate.get() == raw_first);
  CHECK(cache.stats().hits == 1);
  CHECK(cache.stats().misses == 1);
  CHECK(cache.stats().loads == 1);
  CHECK(first.use_count() == 3);
  first.reset();
  duplicate.reset();
  CHECK(cache.stats().residentBlocks == 1);

  auto second = cache.get(1);
  CHECK(second && second->block_id() == 1);
  second.reset();
  CHECK(cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes * 2);
  auto recent = cache.get(0);
  {
    auto hit = recent;
    (void)hit;
  }
  recent.reset();
  auto third = cache.get(2);
  CHECK(third && third->block_id() == 2);
  third.reset();
  CHECK(!cache.contains(1));
  CHECK(cache.contains(0));
  CHECK(cache.contains(2));
  CHECK(cache.stats().evictions == 1);
  CHECK(cache.stats().hits == 2);
  CHECK(cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes * 2);

  auto pin_manager = std::make_shared<runtime::MemoryManager>();
  pin_manager->set_limit(runtime::MemoryCategory::DecodedBlocks, block_bytes);
  runtime::BlockCache pinned_cache(dataset, pin_manager);
  auto pinned = pinned_cache.get(0);
  CHECK(pinned_cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes);
  CHECK(throws_budget([&] { (void)pinned_cache.get(1); }));
  CHECK(!pinned_cache.contains(1));
  CHECK(pinned_cache.contains(0));
  CHECK(pinned_cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes);
  pinned.reset();
  auto next = pinned_cache.get(1);
  CHECK(next && next->block_id() == 1);
  CHECK(!pinned_cache.contains(0));
  CHECK(pinned_cache.contains(1));
  CHECK(pinned_cache.stats().evictions == 1);
  CHECK(pinned_cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes);
  next.reset();

  auto kept = pinned_cache.get(1);
  CHECK(kept && pinned_cache.contains(1));
  pinned_cache.clear();
  CHECK(!pinned_cache.contains(1));
  CHECK(pinned_cache.resident_count() == 0);
  CHECK(pinned_cache.resident_bytes() == 0);
  CHECK(pinned_cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes);
  kept.reset();
  CHECK(pinned_cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == 0);

  auto tiny_manager = std::make_shared<runtime::MemoryManager>();
  tiny_manager->set_limit(runtime::MemoryCategory::DecodedBlocks, block_bytes / 2);
  runtime::BlockCache tiny_cache(dataset, tiny_manager);
  CHECK(throws_budget([&] { (void)tiny_cache.get(0); }));
  CHECK(!tiny_cache.contains(0));
  CHECK(tiny_cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == 0);

  auto evict_manager = std::make_shared<runtime::MemoryManager>();
  runtime::BlockCache evict_cache(dataset, evict_manager);
  auto handle = evict_cache.get(0);
  CHECK(evict_cache.evict(0));
  CHECK(!evict_cache.contains(0));
  CHECK(evict_cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes);
  handle.reset();
  CHECK(evict_cache.memory_manager()->used(runtime::MemoryCategory::DecodedBlocks) == 0);
  CHECK(!evict_cache.evict(0));

  const auto unlimited_cache = runtime::BlockCache(dataset);
  CHECK(unlimited_cache.memory_manager() != nullptr);
}

void test_resident_block_lifetime(const fs::path& directory) {
  const auto file = make_test_file(directory);
  const auto dataset = npcf::Dataset::open(file);
  auto manager = std::make_shared<runtime::MemoryManager>();
  manager->set_limit(runtime::MemoryCategory::DecodedBlocks, 1024 * 1024);
  {
    auto block = memory::make_ref<runtime::ResidentBlock>(manager, std::uint64_t{7}, dataset.readBlock(0));
    CHECK(block->block_id() == 7);
    CHECK(block->block().size() == 64);
    CHECK(block.use_count() == 1);
    CHECK(manager->used(runtime::MemoryCategory::DecodedBlocks) == block->byte_size());
    auto copy = block;
    CHECK(block.use_count() == 2);
    block.reset();
    CHECK(manager->used(runtime::MemoryCategory::DecodedBlocks) == copy->byte_size());
    copy.reset();
    CHECK(manager->used(runtime::MemoryCategory::DecodedBlocks) == 0);
  }
  CHECK(manager->used(runtime::MemoryCategory::DecodedBlocks) == 0);
}

void test_block_cache_concurrency(const fs::path& directory) {
  const auto file = make_test_file(directory);
  const auto dataset = npcf::Dataset::open(file);
  const auto block_bytes = runtime::decoded_block_bytes(dataset.readBlock(0));
  auto manager = std::make_shared<runtime::MemoryManager>();
  manager->set_limit(runtime::MemoryCategory::DecodedBlocks, block_bytes * 2);
  runtime::BlockCache cache(dataset, manager);

  constexpr int thread_count = 8;
  std::array<const runtime::ResidentBlock*, thread_count> pointers{};
  std::vector<std::thread> threads;
  threads.reserve(thread_count);
  for (int i = 0; i < thread_count; ++i) {
    threads.emplace_back([&cache, &pointers, i] {
      auto block = cache.get(0);
      pointers[static_cast<std::size_t>(i)] = block.get();
      std::this_thread::yield();
    });
  }
  for (auto& thread : threads) thread.join();

  const auto* expected = pointers[0];
  CHECK(expected != nullptr);
  for (const auto* pointer : pointers) CHECK(pointer == expected);
  const auto stats = cache.stats();
  CHECK(stats.loads == 1);
  CHECK(stats.residentBlocks == 1);
  CHECK(stats.hits + stats.misses == static_cast<std::uint64_t>(thread_count));
  CHECK(manager->used(runtime::MemoryCategory::DecodedBlocks) == block_bytes);
  CHECK(cache.contains(0));
}

}  // namespace

int main(int argc, char** argv) {
  try {
    const fs::path directory = argc > 1 ? argv[1] : fs::temp_directory_path() / "qoralis-runtime-tests";
    fs::create_directories(directory);
    test_memory_manager();
    test_block_cache(directory);
    test_resident_block_lifetime(directory);
    test_block_cache_concurrency(directory);
  } catch (const std::exception& error) {
    std::cerr << "unexpected exception: " << error.what() << '\n';
    return 1;
  }
  if (failures) {
    std::cerr << failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "qoralis runtime tests passed\n";
  return 0;
}
