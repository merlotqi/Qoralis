#include "qoralis/model/attribute.hpp"

#include <cstring>
#include <limits>
#include <utility>

#include "qoralis/core/status.hpp"

namespace qoralis::model {
namespace {
bool valid_scalar_type(ScalarType type) noexcept {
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
  throw core::Error(core::ErrorCode::InvalidArgument, "Unsupported scalar type");
}

AttributeSchema::AttributeSchema(std::vector<Attribute> attributes) : attributes_(std::move(attributes)) {
  for (std::size_t i = 0; i < attributes_.size(); ++i) {
    const auto& attribute = attributes_[i];
    if (attribute.name.empty())
      throw core::Error(core::ErrorCode::InvalidArgument, "Attribute name must not be empty");
    if (attribute.components == 0)
      throw core::Error(core::ErrorCode::InvalidArgument, "Attribute must have at least one component");
    if (!valid_scalar_type(attribute.type))
      throw core::Error(core::ErrorCode::InvalidArgument, "Unsupported attribute scalar type");
    for (std::size_t j = 0; j < i; ++j) {
      const auto& previous = attributes_[j];
      if (previous.name == attribute.name)
        throw core::Error(core::ErrorCode::InvalidArgument, "Duplicate attribute name");
      if (attribute.semantic != AttributeSemantic::Custom && previous.semantic == attribute.semantic)
        throw core::Error(core::ErrorCode::InvalidArgument, "Duplicate standard attribute semantic");
    }
  }
}

const Attribute& AttributeSchema::at(std::size_t index) const {
  if (index >= attributes_.size())
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute index outside schema");
  return attributes_[index];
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

AttributeColumn::AttributeColumn(const Attribute& attribute, std::size_t point_count,
                                 memory::Allocator* allocator)
    : AttributeColumn(attribute.type, attribute.components, point_count, allocator) {}

AttributeColumn::AttributeColumn(ScalarType type, std::uint8_t components, std::size_t point_count,
                                 memory::Allocator* allocator)
    : type_(type), components_(components), points_(point_count) {
  if (components_ == 0)
    throw core::Error(core::ErrorCode::InvalidArgument, "Attribute must have at least one component");
  if (!valid_scalar_type(type_))
    throw core::Error(core::ErrorCode::InvalidArgument, "Unsupported scalar type");
  if (points_ > std::numeric_limits<std::size_t>::max() / components_)
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute column size overflow");
  const std::size_t elements = points_ * components_;
  const std::size_t elementSize = scalar_size(type_);
  if (elements > std::numeric_limits<std::size_t>::max() / elementSize)
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute column byte size overflow");
  buffer_ = memory::Buffer(elements * elementSize, alignof(std::max_align_t), allocator);
}

AttributeColumn::AttributeColumn(const AttributeColumn& other)
    : type_(other.type_),
      components_(other.components_),
      points_(other.points_),
      buffer_(other.buffer_.clone()) {}

AttributeColumn& AttributeColumn::operator=(const AttributeColumn& other) {
  if (this != &other) {
    type_ = other.type_;
    components_ = other.components_;
    points_ = other.points_;
    buffer_ = other.buffer_.clone();
  }
  return *this;
}

std::span<const std::byte> AttributeColumn::component_bytes(std::size_t component) const {
  if (component >= components_)
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute component outside range");
  const std::size_t stride = points_ * scalar_size(type_);
  return buffer_.bytes().subspan(component * stride, stride);
}

std::span<std::byte> AttributeColumn::component_bytes(std::size_t component) {
  if (component >= components_)
    throw core::Error(core::ErrorCode::OutOfRange, "Attribute component outside range");
  const std::size_t stride = points_ * scalar_size(type_);
  return buffer_.bytes().subspan(component * stride, stride);
}

}  // namespace qoralis::model
