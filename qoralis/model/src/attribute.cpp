#include "qoralis/model/attribute.hpp"

#include <limits>
#include <stdexcept>
#include <type_traits>

namespace qoralis::model {
namespace {
bool valid_scalar_type(ScalarType type) {
  switch (type) {
    case ScalarType::UInt8:
    case ScalarType::UInt16:
    case ScalarType::Int16:
    case ScalarType::Int32:
    case ScalarType::UInt32:
    case ScalarType::UInt64:
    case ScalarType::Float32:
    case ScalarType::Float64:
      return true;
  }
  return false;
}
}  // namespace

std::size_t scalar_size(ScalarType type) {
  switch (type) {
    case ScalarType::UInt8:
      return 1;
    case ScalarType::UInt16:
    case ScalarType::Int16:
      return 2;
    case ScalarType::Int32:
    case ScalarType::UInt32:
    case ScalarType::Float32:
      return 4;
    case ScalarType::UInt64:
    case ScalarType::Float64:
      return 8;
  }
  throw std::invalid_argument("Unsupported scalar type");
}

AttributeSchema::AttributeSchema(std::vector<Attribute> attributes) : attributes_(std::move(attributes)) {
  for (std::size_t i = 0; i < attributes_.size(); ++i) {
    const auto& attribute = attributes_[i];
    if (attribute.name.empty()) throw std::invalid_argument("Attribute name must not be empty");
    if (attribute.components == 0) throw std::invalid_argument("Attribute must have at least one component");
    if (!valid_scalar_type(attribute.type)) throw std::invalid_argument("Unsupported attribute scalar type");
    for (std::size_t j = 0; j < i; ++j) {
      const auto& previous = attributes_[j];
      if (previous.name == attribute.name) throw std::invalid_argument("Duplicate attribute name");
      if (attribute.semantic != AttributeSemantic::Custom && previous.semantic == attribute.semantic)
        throw std::invalid_argument("Duplicate standard attribute semantic");
    }
  }
}

std::optional<std::size_t> AttributeSchema::find(AttributeSemantic semantic) const noexcept {
  if (semantic == AttributeSemantic::Custom) return std::nullopt;
  for (std::size_t i = 0; i < attributes_.size(); ++i)
    if (attributes_[i].semantic == semantic) return i;
  return std::nullopt;
}

std::optional<std::size_t> AttributeSchema::find(std::string_view name) const noexcept {
  for (std::size_t i = 0; i < attributes_.size(); ++i)
    if (std::string_view(attributes_[i].name) == name) return i;
  return std::nullopt;
}

AttributeColumn::AttributeColumn(const Attribute& attribute, std::size_t point_count)
    : AttributeColumn(attribute.type, attribute.components, point_count) {}

AttributeColumn::AttributeColumn(ScalarType type, std::uint8_t components, std::size_t point_count)
    : type_(type), components_(components), points_(point_count) {
  if (components_ == 0) throw std::invalid_argument("Attribute must have at least one component");
  if (!valid_scalar_type(type_)) throw std::invalid_argument("Unsupported scalar type");
  if (points_ > std::numeric_limits<std::size_t>::max() / components_)
    throw std::length_error("Attribute column size overflow");
  const auto elements = points_ * components_;
  switch (type_) {
    case ScalarType::UInt8:
      storage_ = std::vector<std::uint8_t>(elements);
      break;
    case ScalarType::UInt16:
      storage_ = std::vector<std::uint16_t>(elements);
      break;
    case ScalarType::Int16:
      storage_ = std::vector<std::int16_t>(elements);
      break;
    case ScalarType::Int32:
      storage_ = std::vector<std::int32_t>(elements);
      break;
    case ScalarType::UInt32:
      storage_ = std::vector<std::uint32_t>(elements);
      break;
    case ScalarType::UInt64:
      storage_ = std::vector<std::uint64_t>(elements);
      break;
    case ScalarType::Float32:
      storage_ = std::vector<float>(elements);
      break;
    case ScalarType::Float64:
      storage_ = std::vector<double>(elements);
      break;
  }
}

std::size_t AttributeColumn::byte_size() const noexcept {
  return points_ * components_ * scalar_size(type_);
}

std::span<const std::byte> AttributeColumn::component_bytes(std::size_t component) const {
  if (component >= components_) throw std::out_of_range("Attribute component outside range");
  return std::visit(
      [&](const auto& values) -> std::span<const std::byte> {
        using T = typename std::decay_t<decltype(values)>::value_type;
        const auto* begin = reinterpret_cast<const std::byte*>(values.data() + component * points_);
        return {begin, points_ * sizeof(T)};
      },
      storage_);
}

std::span<std::byte> AttributeColumn::component_bytes(std::size_t component) {
  if (component >= components_) throw std::out_of_range("Attribute component outside range");
  return std::visit(
      [&](auto& values) -> std::span<std::byte> {
        using T = typename std::decay_t<decltype(values)>::value_type;
        auto* begin = reinterpret_cast<std::byte*>(values.data() + component * points_);
        return {begin, points_ * sizeof(T)};
      },
      storage_);
}

}  // namespace qoralis::model
