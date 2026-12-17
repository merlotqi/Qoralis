#include <qoralis/model/attribute.hpp>
#include <qoralis/model/grid.hpp>
#include <qoralis/model/types.hpp>
#include <qoralis/npcf/dataset.hpp>
#include <qoralis/npcf/format.hpp>
#include <qoralis/npcf/writer.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_set>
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
bool throws_exception(F&& function) {
  try {
    function();
  } catch (const std::exception&) {
    return true;
  }
  return false;
}

template <typename F>
bool throws_out_of_range(F&& function) {
  try {
    function();
  } catch (const std::out_of_range&) {
    return true;
  } catch (...) {
  }
  return false;
}

void store_u16(std::byte* destination, std::uint16_t value) {
  destination[0] = static_cast<std::byte>(value & 0xff);
  destination[1] = static_cast<std::byte>((value >> 8) & 0xff);
}

void store_u32(std::byte* destination, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) destination[i] = static_cast<std::byte>((value >> (8 * i)) & 0xff);
}

void store_i32(std::byte* destination, std::int32_t value) {
  store_u32(destination, static_cast<std::uint32_t>(value));
}

void store_f32(std::byte* destination, float value) {
  store_u32(destination, std::bit_cast<std::uint32_t>(value));
}

std::uint16_t load_u16(const std::byte* source) {
  return static_cast<std::uint16_t>(std::to_integer<unsigned>(source[0]) |
                                    (static_cast<std::uint16_t>(std::to_integer<unsigned>(source[1])) << 8));
}

std::int32_t load_i32(const std::byte* source) {
  std::uint32_t value = 0;
  for (int i = 0; i < 4; ++i)
    value |= static_cast<std::uint32_t>(std::to_integer<unsigned>(source[i])) << (8 * i);
  return static_cast<std::int32_t>(value);
}

float load_f32(const std::byte* source) {
  std::uint32_t value = 0;
  for (int i = 0; i < 4; ++i)
    value |= static_cast<std::uint32_t>(std::to_integer<unsigned>(source[i])) << (8 * i);
  return std::bit_cast<float>(value);
}

model::AttributeSchema make_schema() {
  return model::AttributeSchema({
      model::Attribute{"color", model::AttributeSemantic::Color, model::ScalarType::UInt16, 4},
      model::Attribute{"intensity", model::AttributeSemantic::Intensity, model::ScalarType::Float32, 1},
      model::Attribute{"classification", model::AttributeSemantic::Classification, model::ScalarType::UInt8, 1},
      model::Attribute{"gradient", model::AttributeSemantic::Custom, model::ScalarType::Int32, 2},
  });
}

model::GridEncoding make_grid() {
  model::GridEncoding grid;
  grid.offset = {100000.0, 5000000.0, 10.0};
  grid.scale = {0.01, 0.01, 0.001};
  return grid;
}

model::Position3i make_position(std::uint64_t index) {
  return {static_cast<std::int32_t>((index * 13) % 10000),
          static_cast<std::int32_t>((index * 71) % 10000), static_cast<std::int32_t>(index)};
}

std::vector<std::byte> make_attributes(const model::AttributeSchema& schema, std::uint64_t index) {
  std::vector<std::byte> attributes(npcf::attribute_bytes(schema));
  const auto color = npcf::attribute_offset(schema, 0);
  const auto intensity = npcf::attribute_offset(schema, 1);
  const auto classification = npcf::attribute_offset(schema, 2);
  const auto gradient = npcf::attribute_offset(schema, 3);
  store_u16(attributes.data() + color + 0, static_cast<std::uint16_t>((index * 257) & 0xffff));
  store_u16(attributes.data() + color + 2, static_cast<std::uint16_t>((index * 13) & 0xffff));
  store_u16(attributes.data() + color + 4, static_cast<std::uint16_t>((index * 7) & 0xffff));
  store_u16(attributes.data() + color + 6, 0xffff);
  store_f32(attributes.data() + intensity, static_cast<float>(index) * 0.5f);
  attributes[classification] = static_cast<std::byte>(index % 7);
  store_i32(attributes.data() + gradient + 0, static_cast<std::int32_t>(index) * 2);
  store_i32(attributes.data() + gradient + 4, -static_cast<std::int32_t>(index) * 3);
  return attributes;
}

void test_roundtrip(const fs::path& directory) {
  const auto schema = make_schema();
  const auto grid = make_grid();
  const auto file = directory / "roundtrip.npcf";
  constexpr std::uint64_t pointCount = 10037;

  npcf::WriteOptions options;
  options.blockPoints = 257;
  options.sortMemoryMiB = 1;
  options.compress = true;
  options.overwrite = true;

  model::Position3i expectedLo = make_position(0);
  model::Position3i expectedHi = expectedLo;
  std::vector<model::Position3i> positions(static_cast<std::size_t>(pointCount));
  {
    npcf::Writer writer(file, grid, schema, options);
    for (std::uint64_t i = 0; i < pointCount; ++i) {
      const auto position = make_position(i);
      positions[static_cast<std::size_t>(i)] = position;
      for (std::size_t k = 0; k < 3; ++k) {
        if (position[k] < expectedLo[k]) expectedLo[k] = position[k];
        if (position[k] > expectedHi[k]) expectedHi[k] = position[k];
      }
      const auto attributes = make_attributes(schema, i);
      CHECK(writer.append(position, attributes) == i);
    }
    const auto metadata = writer.finish();
    CHECK(metadata.pointCount == pointCount);
    CHECK(metadata.blockCount == 40);
    CHECK(metadata.nodeCount == 46);
    CHECK(metadata.blockPoints == 257);
    CHECK(metadata.grid == grid);
    CHECK(metadata.gridBounds.min == expectedLo);
    CHECK(metadata.gridBounds.max == expectedHi);
    CHECK(metadata.previewColorShift == 8);
    CHECK(metadata.schema.attributes() == schema.attributes());
    CHECK(metadata.fileBytes > npcf::kHeaderBytes);
  }

  const auto dataset = npcf::Dataset::open(file);
  const auto& metadata = dataset.metadata();
  CHECK(metadata.pointCount == pointCount);
  CHECK(metadata.schema.attributes() == schema.attributes());
  CHECK(metadata.grid == grid);
  const auto root = dataset.root();
  CHECK(root.has_value());
  if (root) {
    CHECK(root->level >= 1);
    CHECK(root->pointCount == pointCount);
    CHECK(root->displayCount == pointCount);
    const auto samples = dataset.readDisplay(root->id);
    const auto ids = dataset.displayIds(root->id);
    CHECK(samples.size() == pointCount);
    CHECK(ids.size() == pointCount);
    for (const auto id : ids) CHECK(id < pointCount);
  }

  std::unordered_set<model::PointId> seen;
  for (std::uint64_t blockId = 0; blockId < metadata.blockCount; ++blockId) {
    const auto block = dataset.readBlock(blockId);
    CHECK(!block.empty());
    CHECK(block.size() <= metadata.blockPoints);
    const auto color = dataset.readColumn(blockId, 0);
    const auto intensity = dataset.readColumn(blockId, 1);
    const auto classification = dataset.readColumn(blockId, 2);
    const auto gradient = dataset.readColumn(blockId, 3);
    CHECK(color.component_count() == 4);
    CHECK(color.component<std::uint16_t>(0).size() == block.size());
    for (std::size_t i = 0; i < block.size(); ++i) {
      const auto id = block.ids()[i];
      CHECK(id < pointCount);
      CHECK(seen.insert(id).second);
      const auto index = static_cast<std::uint64_t>(id);
      CHECK(block.positions().point(i) == positions[static_cast<std::size_t>(id)]);
      CHECK(color.component<std::uint16_t>(0)[i] == static_cast<std::uint16_t>((index * 257) & 0xffff));
      CHECK(color.component<std::uint16_t>(1)[i] == static_cast<std::uint16_t>((index * 13) & 0xffff));
      CHECK(color.component<std::uint16_t>(2)[i] == static_cast<std::uint16_t>((index * 7) & 0xffff));
      CHECK(color.component<std::uint16_t>(3)[i] == 0xffff);
      CHECK(intensity.component<float>(0)[i] == static_cast<float>(index) * 0.5f);
      CHECK(classification.component<std::uint8_t>(0)[i] == static_cast<std::uint8_t>(index % 7));
      CHECK(gradient.component<std::int32_t>(0)[i] == static_cast<std::int32_t>(index) * 2);
      CHECK(gradient.component<std::int32_t>(1)[i] == -static_cast<std::int32_t>(index) * 3);
    }
  }
  CHECK(seen.size() == pointCount);

  const auto leaf = dataset.node(0);
  CHECK(leaf.leaf());
  const auto leafSamples = dataset.readDisplay(0);
  const auto leafIds = dataset.displayIds(0);
  const auto leafBlock = dataset.readBlock(0);
  CHECK(leafSamples.size() == leafBlock.size());
  CHECK(leafIds == leafBlock.ids());
  for (std::size_t i = 0; i < leafSamples.size(); ++i) {
    CHECK(leafSamples[i].position == leafBlock.positions().point(i));
    const auto id = leafBlock.ids()[i];
    const auto expectedRed = static_cast<std::uint8_t>(((id * 257) & 0xffff) >> 8);
    CHECK(leafSamples[i].red == expectedRed);
    CHECK(leafSamples[i].classification == static_cast<std::uint8_t>(id % 7));
  }

  for (const auto id : {model::PointId{0}, model::PointId{1}, model::PointId{37}, model::PointId{9999},
                        model::PointId{10036}}) {
    const auto location = dataset.locate(id);
    CHECK(location.block < metadata.blockCount);
    const auto record = dataset.readPoint(id);
    CHECK(record.id == id);
    CHECK(record.position == positions[static_cast<std::size_t>(id)]);
    CHECK(record.attributes.size() == npcf::attribute_bytes(schema));
    const auto index = static_cast<std::uint64_t>(id);
    const auto color = npcf::attribute_offset(schema, 0);
    const auto intensity = npcf::attribute_offset(schema, 1);
    const auto classification = npcf::attribute_offset(schema, 2);
    const auto gradient = npcf::attribute_offset(schema, 3);
    CHECK(load_u16(record.attributes.data() + color + 0) == static_cast<std::uint16_t>((index * 257) & 0xffff));
    CHECK(load_f32(record.attributes.data() + intensity) == static_cast<float>(index) * 0.5f);
    CHECK(std::to_integer<std::uint8_t>(record.attributes[classification]) ==
          static_cast<std::uint8_t>(index % 7));
    CHECK(load_i32(record.attributes.data() + gradient + 0) == static_cast<std::int32_t>(index) * 2);
    CHECK(load_i32(record.attributes.data() + gradient + 4) == -static_cast<std::int32_t>(index) * 3);
  }

  CHECK(throws_out_of_range([&] { (void)dataset.readBlock(metadata.blockCount); }));
  CHECK(throws_out_of_range([&] { (void)dataset.readColumn(0, 99); }));
  CHECK(throws_out_of_range([&] { (void)dataset.locate(pointCount); }));
  CHECK(throws_out_of_range([&] { (void)dataset.node(metadata.nodeCount); }));

  dataset.verify();

  const auto corrupt = directory / "corrupt.npcf";
  fs::copy_file(file, corrupt, fs::copy_options::overwrite_existing);
  {
    std::fstream stream(corrupt, std::ios::binary | std::ios::in | std::ios::out);
    stream.seekg(-1, std::ios::end);
    char byte = 0;
    stream.read(&byte, 1);
    byte = static_cast<char>(byte ^ 0x5a);
    stream.seekp(-1, std::ios::end);
    stream.write(&byte, 1);
  }
  const auto corruptDataset = npcf::Dataset::open(corrupt);
  CHECK(throws_exception([&] { corruptDataset.verify(); }));

  {
    std::fstream stream(corrupt, std::ios::binary | std::ios::in | std::ios::out);
    char byte = 0;
    stream.seekg(0);
    stream.read(&byte, 1);
    byte = static_cast<char>(byte ^ 0xff);
    stream.seekp(0);
    stream.write(&byte, 1);
  }
  CHECK(throws_exception([&] { (void)npcf::Dataset::open(corrupt); }));
}

void test_empty(const fs::path& directory) {
  const auto schema = make_schema();
  const auto grid = make_grid();
  const auto file = directory / "empty.npcf";
  npcf::WriteOptions options;
  options.blockPoints = 257;
  options.sortMemoryMiB = 1;
  options.compress = true;
  options.overwrite = true;
  npcf::Writer writer(file, grid, schema, options);
  const auto metadata = writer.finish();
  CHECK(metadata.pointCount == 0);
  CHECK(metadata.blockCount == 0);
  CHECK(metadata.nodeCount == 0);
  const auto dataset = npcf::Dataset::open(file);
  CHECK(dataset.metadata().pointCount == 0);
  CHECK(!dataset.root().has_value());
  CHECK(throws_out_of_range([&] { (void)dataset.readBlock(0); }));
  CHECK(throws_out_of_range([&] { (void)dataset.locate(0); }));
  dataset.verify();
}

void test_uncompressed(const fs::path& directory) {
  const auto schema = make_schema();
  const auto grid = make_grid();
  const auto file = directory / "uncompressed.npcf";
  npcf::WriteOptions options;
  options.blockPoints = 64;
  options.sortMemoryMiB = 1;
  options.compress = false;
  options.overwrite = true;
  npcf::Writer writer(file, grid, schema, options);
  for (std::uint64_t i = 0; i < 200; ++i) {
    const auto id = writer.append(make_position(i), make_attributes(schema, i));
    (void)id;
  }
  const auto metadata = writer.finish();
  CHECK(metadata.pointCount == 200);
  const auto dataset = npcf::Dataset::open(file);
  CHECK(dataset.metadata().pointCount == 200);
  dataset.verify();
  const auto record = dataset.readPoint(123);
  CHECK(record.id == 123);
  CHECK(record.position == make_position(123));
  dataset.verify();
}

}  // namespace

int main(int argc, char** argv) {
  try {
    const fs::path directory = argc > 1 ? argv[1] : fs::temp_directory_path() / "qoralis-npcf-tests";
    fs::create_directories(directory);
    test_roundtrip(directory);
    test_empty(directory);
    test_uncompressed(directory);
  } catch (const std::exception& error) {
    std::cerr << "unexpected exception: " << error.what() << '\n';
    return 1;
  }
  if (failures) {
    std::cerr << failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "qoralis npcf tests passed\n";
  return 0;
}
