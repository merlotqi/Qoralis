#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "qoralis/core/status.hpp"
#include "qoralis/memory/buffer.hpp"

namespace qoralis::model {

enum class ScalarType : std::uint8_t {
  UInt8 = 1,
  UInt16 = 2,
  Int16 = 3,
  Int32 = 4,
  UInt32 = 5,
  UInt64 = 6,
  Float32 = 7,
  Float64 = 8,
};

[[nodiscard]] std::size_t scalar_size(ScalarType type);

template <typename T>
struct ScalarTypeOf;

template <>
struct ScalarTypeOf<std::uint8_t> {
  static constexpr ScalarType value = ScalarType::UInt8;
};
template <>
struct ScalarTypeOf<std::uint16_t> {
  static constexpr ScalarType value = ScalarType::UInt16;
};
template <>
struct ScalarTypeOf<std::int16_t> {
  static constexpr ScalarType value = ScalarType::Int16;
};
template <>
struct ScalarTypeOf<std::int32_t> {
  static constexpr ScalarType value = ScalarType::Int32;
};
template <>
struct ScalarTypeOf<std::uint32_t> {
  static constexpr ScalarType value = ScalarType::UInt32;
};
template <>
struct ScalarTypeOf<std::uint64_t> {
  static constexpr ScalarType value = ScalarType::UInt64;
};
template <>
struct ScalarTypeOf<float> {
  static constexpr ScalarType value = ScalarType::Float32;
};
template <>
struct ScalarTypeOf<double> {
  static constexpr ScalarType value = ScalarType::Float64;
};

template <typename T>
inline constexpr ScalarType scalar_type_v = ScalarTypeOf<T>::value;

enum class AttributeSemantic : std::uint16_t {
  Custom = 0,
  Color = 1,
  Normal = 2,
  Intensity = 3,
  Classification = 4,
  ReturnNumber = 5,
  NumberOfReturns = 6,
  ScanAngle = 7,
  PointSourceId = 8,
  UserData = 9,
  GpsTime = 10,
  Nir = 11,
};

struct Attribute {
  std::string name;
  AttributeSemantic semantic = AttributeSemantic::Custom;
  ScalarType type = ScalarType::Float32;
  std::uint8_t components = 1;

  bool operator==(const Attribute&) const = default;
};

class AttributeSchema {
 public:
  AttributeSchema() = default;
  explicit AttributeSchema(std::vector<Attribute> attributes);

  [[nodiscard]] const std::vector<Attribute>& attributes() const noexcept { return attributes_; }
  [[nodiscard]] std::size_t size() const noexcept { return attributes_.size(); }
  [[nodiscard]] bool empty() const noexcept { return attributes_.empty(); }

  [[nodiscard]] const Attribute& operator[](std::size_t index) const { return attributes_[index]; }
  [[nodiscard]] const Attribute& at(std::size_t index) const;

  [[nodiscard]] std::optional<std::size_t> find(AttributeSemantic semantic) const noexcept;
  [[nodiscard]] std::optional<std::size_t> find(std::string_view name) const noexcept;

 private:
  std::vector<Attribute> attributes_;
};

// Owns one typed attribute column for a point block. Components are stored
// component-major (SoA): component c occupies [c * points, (c + 1) * points).
class AttributeColumn {
 public:
  AttributeColumn() = default;
  AttributeColumn(const Attribute& attribute, std::size_t point_count,
                  memory::Allocator* allocator = nullptr);
  AttributeColumn(ScalarType type, std::uint8_t components, std::size_t point_count,
                  memory::Allocator* allocator = nullptr);

  AttributeColumn(const AttributeColumn& other);
  AttributeColumn& operator=(const AttributeColumn& other);
  AttributeColumn(AttributeColumn&&) noexcept = default;
  AttributeColumn& operator=(AttributeColumn&&) noexcept = default;
  ~AttributeColumn() = default;

  [[nodiscard]] std::size_t size() const noexcept { return points_; }
  [[nodiscard]] std::uint8_t component_count() const noexcept { return components_; }
  [[nodiscard]] ScalarType type() const noexcept { return type_; }
  [[nodiscard]] std::size_t byte_size() const noexcept { return buffer_.size(); }

  [[nodiscard]] std::span<const std::byte> component_bytes(std::size_t component) const;
  [[nodiscard]] std::span<std::byte> component_bytes(std::size_t component);

  template <typename T>
  [[nodiscard]] std::span<const T> component(std::size_t component) const;

  template <typename T>
  [[nodiscard]] std::span<T> component(std::size_t component);

 private:
  ScalarType type_ = ScalarType::UInt8;
  std::uint8_t components_ = 1;
  std::size_t points_ = 0;
  memory::Buffer buffer_;
};

template <typename T>
std::span<const T> AttributeColumn::component(std::size_t component) const {
  if (component >= components_)
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute component outside range");
  if (type_ != scalar_type_v<T>)
    throw core::Error(core::ErrorCode::InvalidArgument, "Attribute column type mismatch");
  const auto bytes = buffer_.bytes();
  const auto* data = reinterpret_cast<const T*>(bytes.data() + component * points_ * sizeof(T));
  return {data, points_};
}

template <typename T>
std::span<T> AttributeColumn::component(std::size_t component) {
  if (component >= components_)
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute component outside range");
  if (type_ != scalar_type_v<T>)
    throw core::Error(core::ErrorCode::InvalidArgument, "Attribute column type mismatch");
  auto bytes = buffer_.bytes();
  auto* data = reinterpret_cast<T*>(bytes.data() + component * points_ * sizeof(T));
  return {data, points_};
}

}  // namespace qoralis::model
