#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace qoralis::core {

enum class ErrorCode : std::uint32_t {
  Ok = 0,
  InvalidArgument,
  OutOfRange,
  NotFound,
  Unsupported,
  InvalidState,
  CorruptedData,
  IoError,
  Cancelled,
  OutOfMemory,
  VersionMismatch,
  InternalError,
};

[[nodiscard]] std::string_view error_code_name(ErrorCode code) noexcept;

// Explicit error state for API boundaries. Success is cheap (code only, no
// heap allocation unless a message is present).
class Status {
 public:
  [[nodiscard]] static Status ok() noexcept;
  [[nodiscard]] static Status error(ErrorCode code, std::string message = {});

  [[nodiscard]] bool is_ok() const noexcept { return code_ == ErrorCode::Ok; }
  [[nodiscard]] ErrorCode code() const noexcept { return code_; }
  [[nodiscard]] const std::string& message() const noexcept { return message_; }
  [[nodiscard]] std::string to_string() const;

  [[nodiscard]] explicit operator bool() const noexcept { return is_ok(); }

 private:
  Status(ErrorCode code, std::string message) noexcept;

  ErrorCode code_ = ErrorCode::Ok;
  std::string message_;
};

}  // namespace qoralis::core
