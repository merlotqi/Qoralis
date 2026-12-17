#include <qoralis/model/attribute.hpp>
#include <qoralis/model/block.hpp>
#include <qoralis/model/grid.hpp>
#include <qoralis/model/local_frame.hpp>
#include <qoralis/model/pointcloud.hpp>

#include <qoralis/core/status.hpp>
#include <qoralis/memory/allocator.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
using namespace qoralis;
using namespace qoralis::model;

int failures = 0;

#define CHECK(condition)                                                                         \
  do {                                                                                           \
    if (!(condition)) {                                                                          \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " << #condition << '\n';      \
      ++failures;                                                                                \
    }                                                                                            \
  } while (false)

bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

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

template <typename F>
bool throws_out_of_range(F&& function) {
  return throws_code(std::forward<F>(function), core::ErrorCode::OutOfRange);
}

AttributeSchema make_schema() {
  return AttributeSchema({
      Attribute{"color", AttributeSemantic::Color, ScalarType::UInt8, 4},
      Attribute{"intensity", AttributeSemantic::Intensity, ScalarType::Float32, 1},
      Attribute{"gradient", AttributeSemantic::Custom, ScalarType::Int32, 2},
  });
}

void test_grid() {
  GridEncoding grid;
  grid.offset = {-100000.0, 5000000.0, 10.0};
  grid.scale = {0.001, 0.002, 0.01};
  CHECK(grid.valid());

  const Position3i position{1234, -5678, 90};
  const auto world = grid.decode(position);
  CHECK(near(world[0], -100000.0 + 1234 * 0.001, 1e-12));
  CHECK(near(world[1], 5000000.0 - 5678 * 0.002, 1e-12));
  CHECK(near(world[2], 10.0 + 90 * 0.01, 1e-12));

  GridEncoding invalid = grid;
  invalid.scale[1] = 0.0;
  CHECK(!invalid.valid());

  invalid = grid;
  invalid.offset[2] = std::numeric_limits<double>::infinity();
  CHECK(!invalid.valid());
}

void test_schema_and_columns() {
  const auto schema = make_schema();
  CHECK(schema.size() == 3);
  CHECK(schema.find("intensity") == std::optional<std::size_t>(1));
  CHECK(schema.find(AttributeSemantic::Color) == std::optional<std::size_t>(0));
  CHECK(!schema.find(AttributeSemantic::Normal).has_value());
  CHECK(!schema.find("missing").has_value());
  CHECK(!schema.find(AttributeSemantic::Custom).has_value());

  CHECK(throws_invalid([] {
    AttributeSchema{{Attribute{"a"}, Attribute{"a"}}};
  }));
  CHECK(throws_invalid([] {
    AttributeSchema{{Attribute{"a", AttributeSemantic::Color}, Attribute{"b", AttributeSemantic::Color}}};
  }));
  CHECK(throws_invalid([] {
    AttributeSchema{{Attribute{"a", AttributeSemantic::Custom, ScalarType::Float32, 0}}};
  }));

  AttributeColumn column(ScalarType::UInt16, 2, 3);
  CHECK(column.size() == 3);
  CHECK(column.component_count() == 2);
  CHECK(column.byte_size() == 12);
  auto lower = column.component<std::uint16_t>(0);
  auto upper = column.component<std::uint16_t>(1);
  lower[0] = 10;
  upper[0] = 20;
  CHECK(column.component<std::uint16_t>(0)[0] == 10);
  CHECK(column.component<std::uint16_t>(1)[0] == 20);
  CHECK(column.component_bytes(1).size() == 6);
  CHECK(throws_invalid([&] { (void)column.component<std::uint32_t>(0); }));
  CHECK(throws_out_of_range([&] { (void)column.component_bytes(2); }));
}

PointBlock make_block(const AttributeSchema& schema, PointId first_id, const std::vector<Position3i>& positions) {
  PointBlockBuilder builder(schema, positions.size(), first_id);
  for (std::size_t i = 0; i < positions.size(); ++i) builder.set_position(i, positions[i]);
  for (std::size_t i = 0; i < positions.size(); ++i) {
    builder.attribute(0).component<std::uint8_t>(0)[i] = static_cast<std::uint8_t>(i);
    builder.attribute(0).component<std::uint8_t>(1)[i] = static_cast<std::uint8_t>(i + 1);
    builder.attribute(0).component<std::uint8_t>(2)[i] = static_cast<std::uint8_t>(i + 2);
    builder.attribute(0).component<std::uint8_t>(3)[i] = 255;
    builder.attribute(1).component<float>(0)[i] = static_cast<float>(i) * 0.5f;
    builder.attribute(2).component<std::int32_t>(0)[i] = static_cast<std::int32_t>(i) * 2;
    builder.attribute(2).component<std::int32_t>(1)[i] = static_cast<std::int32_t>(i) * -3;
  }
  return builder.build();
}

void test_block_and_cloud() {
  const auto schema = make_schema();
  auto block1 = make_block(schema, 10, {{1, 2, 3}, {-5, 7, 9}});
  auto block2 = make_block(schema, 20, {{4, -1, 0}});

  CHECK(block1.size() == 2);
  CHECK(block1.ids()[0] == 10);
  CHECK(block1.ids()[1] == 11);
  CHECK(block1.grid_bounds().min == (Position3i{-5, 2, 3}));
  CHECK(block1.grid_bounds().max == (Position3i{1, 7, 9}));
  CHECK(block1.attribute(0).component<std::uint8_t>(3)[1] == 255);
  CHECK(block1.attribute(1).component<float>(0)[1] == 0.5f);
  CHECK(block1.attribute(2).component<std::int32_t>(1)[1] == -3);
  CHECK(throws_invalid([&] { (void)block1.attribute(0).component<std::int32_t>(0); }));

  GridEncoding grid;
  grid.offset = {1000.0, 2000.0, 3000.0};
  grid.scale = {0.5, 0.25, 2.0};

  std::vector<PointBlock> blocks;
  blocks.push_back(block1);
  blocks.push_back(std::move(block2));
  PointCloud cloud(grid, schema, std::move(blocks));

  CHECK(cloud.block_count() == 2);
  CHECK(cloud.point_count() == 3);
  CHECK(!cloud.empty());

  const auto grid_bounds = cloud.grid_bounds();
  CHECK(grid_bounds.has_value());
  CHECK(grid_bounds->min == (Position3i{-5, -1, 0}));
  CHECK(grid_bounds->max == (Position3i{4, 7, 9}));

  const auto bounds = cloud.bounds();
  CHECK(bounds.has_value());
  CHECK(near(bounds->min[0], grid.decode({-5, -1, 0})[0], 1e-12));
  CHECK(near(bounds->max[1], grid.decode({4, 7, 9})[1], 1e-12));

  const auto world = cloud.world_position(0, 1);
  CHECK(near(world[0], 1000.0 - 5 * 0.5, 1e-12));
  CHECK(near(world[1], 2000.0 + 7 * 0.25, 1e-12));
  CHECK(near(world[2], 3000.0 + 9 * 2.0, 1e-12));
  CHECK(throws_out_of_range([&] { (void)cloud.world_position(2, 0); }));
  CHECK(throws_out_of_range([&] { (void)cloud.world_position(0, 2); }));

  const AttributeSchema wrong_type({
      Attribute{"color", AttributeSemantic::Color, ScalarType::UInt16, 4},
      Attribute{"intensity", AttributeSemantic::Intensity, ScalarType::Float32, 1},
      Attribute{"gradient", AttributeSemantic::Custom, ScalarType::Int32, 2},
  });
  CHECK(throws_invalid([&] { PointCloud bad(grid, wrong_type, {block1}); }));

  const AttributeSchema wrong_count({
      Attribute{"color", AttributeSemantic::Color, ScalarType::UInt8, 4},
  });
  CHECK(throws_invalid([&] { PointCloud bad(grid, wrong_count, {block1}); }));

  GridEncoding invalid_grid = grid;
  invalid_grid.scale[0] = -1.0;
  CHECK(throws_invalid([&] { PointCloud bad(invalid_grid, schema); }));

  PointCloud empty(grid, schema);
  CHECK(empty.empty());
  CHECK(empty.block_count() == 0);
  CHECK(!empty.grid_bounds().has_value());
  CHECK(!empty.bounds().has_value());
}

void test_local_frame() {
  GridEncoding grid;
  grid.offset = {5'000'000'000.0, -3'000'000'000.0, 1'000'000'000.0};
  grid.scale = {0.001, 0.001, 0.001};
  CHECK(grid.valid());

  const Position3i reference{12345, -6789, 42};
  const Position3d origin = grid.decode(reference);
  const Position3i offset_point{reference[0] + 1000, reference[1] + 2000, reference[2] - 500};

  const LocalFrame frame(grid, origin);
  CHECK(frame.uniforms().reference == reference);
  CHECK(near(frame.uniforms().base[0], 0.0, 1e-6));
  CHECK(near(frame.uniforms().base[1], 0.0, 1e-6));
  CHECK(near(frame.uniforms().base[2], 0.0, 1e-6));
  CHECK(near(frame.uniforms().scale[0], 0.001f, 1e-9));

  const auto local = frame.to_local(offset_point);
  CHECK(near(local[0], 1.0, 1e-5));
  CHECK(near(local[1], 2.0, 1e-5));
  CHECK(near(local[2], -0.5, 1e-5));

  const auto schema = make_schema();
  auto block = make_block(schema, 0, {reference, offset_point});
  const auto locals = frame.local_positions(block);
  CHECK(locals.size() == 2);
  CHECK(near(locals[0][0], 0.0, 1e-6));
  CHECK(near(locals[1][0], 1.0, 1e-5));
  CHECK(near(locals[1][1], 2.0, 1e-5));
  CHECK(near(locals[1][2], -0.5, 1e-5));

  const GridBounds bounds{{reference[0], reference[1], reference[2]},
                          {reference[0] + 10, reference[1] + 10, reference[2] + 10}};
  const Position3d far_origin = grid.decode({reference[0] + 1000, reference[1], reference[2]});
  const LocalFrame block_frame(grid, far_origin, bounds);
  CHECK(block_frame.uniforms().reference == (Position3i{reference[0] + 10, reference[1], reference[2]}));
  const auto block_local = block_frame.to_local(reference);
  CHECK(near(block_local[0], -1.0, 1e-5));
  CHECK(near(block_local[1], 0.0, 1e-5));
  CHECK(near(block_local[2], 0.0, 1e-5));

  Position3d bad_origin = origin;
  bad_origin[0] = std::numeric_limits<double>::quiet_NaN();
  CHECK(throws_invalid([&] { LocalFrame bad(grid, bad_origin); }));

  GridBounds bad_bounds{{1, 0, 0}, {0, 0, 0}};
  CHECK(throws_invalid([&] { LocalFrame bad(grid, origin, bad_bounds); }));
}

class CountingAllocator final : public memory::Allocator {
 public:
  void* allocate(std::size_t bytes, std::size_t alignment) override {
    void* memory = system_.allocate(bytes, alignment);
    ++allocations;
    outstanding_bytes += bytes;
    return memory;
  }

  void deallocate(void* memory, std::size_t bytes, std::size_t alignment) noexcept override {
    if (memory) {
      ++deallocations;
      outstanding_bytes -= bytes;
    }
    system_.deallocate(memory, bytes, alignment);
  }

  std::size_t allocations = 0;
  std::size_t deallocations = 0;
  std::size_t outstanding_bytes = 0;

 private:
  memory::SystemAllocator system_;
};

void test_allocator_injection() {
  CountingAllocator allocator;
  {
    PointBlockBuilder builder(make_schema(), 2, 0, &allocator);
    builder.set_position(0, {0, 0, 0});
    builder.set_position(1, {1, 2, 3});
    auto block = builder.build();
    CHECK(block.size() == 2);
    CHECK(block.attribute(0).size() == 2);
    CHECK(allocator.allocations > 0);
    CHECK(allocator.outstanding_bytes > 0);
  }
  CHECK(allocator.deallocations == allocator.allocations);
  CHECK(allocator.outstanding_bytes == 0);
}

}  // namespace

int main() {
  try {
    test_grid();
    test_schema_and_columns();
    test_block_and_cloud();
    test_local_frame();
    test_allocator_injection();
  } catch (const std::exception& error) {
    std::cerr << "unexpected exception: " << error.what() << '\n';
    return 1;
  }
  if (failures) {
    std::cerr << failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "qoralis model tests passed\n";
  return 0;
}
