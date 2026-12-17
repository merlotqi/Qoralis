#include "qoralis/npcf/format.hpp"

#include <limits>
#include <stdexcept>

#include "qoralis/model/attribute.hpp"

namespace qoralis::npcf {

std::size_t attribute_bytes(const model::AttributeSchema& schema) {
  std::size_t total = 0;
  for (const auto& attribute : schema.attributes()) {
    const std::size_t width = scalar_size(attribute.type) * attribute.components;
    if (total > std::numeric_limits<std::size_t>::max() - width) throw std::overflow_error("Attribute row overflow");
    total += width;
  }
  return total;
}

std::size_t attribute_offset(const model::AttributeSchema& schema, std::size_t attribute_index) {
  if (attribute_index >= schema.size()) throw std::out_of_range("Attribute index outside schema");
  std::size_t offset = 0;
  for (std::size_t i = 0; i < attribute_index; ++i)
    offset += scalar_size(schema[i].type) * schema[i].components;
  return offset;
}

}  // namespace qoralis::npcf
