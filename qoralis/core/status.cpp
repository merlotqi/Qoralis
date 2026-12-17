#include "qoralis/core/status.hpp"

#include <stdexcept>
#include <utility>

namespace qoralis::core {

std::string_view error_code_name(ErrorCode code) noexcept {
  switch (code) {
    case ErrorCode::Ok:
      return "Ok";
    case ErrorCode::InvalidArgument:
      return "InvalidArgument";
    case ErrorCode::OutOfRange:
      return "OutOfRange";
    case ErrorCode::NotFound:
      return "NotFound";
    case ErrorCode::Unsupported:
      return "Unsupported";
    case ErrorCode::InvalidState:
      return "InvalidState";
    case ErrorCode::CorruptedData:
      return "CorruptedData";
    case ErrorCode::IoError:
      return "IoError";
    case ErrorCode::Cancelled:
      return "Cancelled";
    case ErrorCode::OutOfMemory:
      return "OutOfMemory";
    case ErrorCode::VersionMismatch:
      return "VersionMismatch";
    case ErrorCode::InternalError:
      return "InternalError";
  }
  return "Unknown";
}

Status::Status(ErrorCode code, std::string message) noexcept : code_(code), message_(std::move(message)) {}

Status Status::ok() noexcept { return Status(ErrorCode::Ok, {}); }

Status Status::error(ErrorCode code, std::string message) {
  if (code == ErrorCode::Ok) throw std::invalid_argument("Status::error requires a non-Ok error code");
  return Status(code, std::move(message));
}

std::string Status::to_string() const {
  if (is_ok()) return std::string(error_code_name(code_));
  std::string result(error_code_name(code_));
  if (!message_.empty()) {
    result += ": ";
    result += message_;
  }
  return result;
}

}  // namespace qoralis::core
