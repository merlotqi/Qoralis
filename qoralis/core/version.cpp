#include "qoralis/core/version.hpp"

#include <string>

namespace qoralis::core {

std::string to_string(const Version& version) {
  return std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
         std::to_string(version.patch);
}

}  // namespace qoralis::core
