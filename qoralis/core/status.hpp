#pragma once

#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace qoralis::core {

enum class ErrorCode : int {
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

// Custom std::error_category for Qoralis errors.
[[nodiscard]] const std::error_category& error_category() noexcept;
[[nodiscard]] std::error_code make_error_code(ErrorCode code) noexcept;

// Exception used by internal APIs. It carries a structured std::error_code
// while still integrating with std::exception / std::system_error.
class Error : public std::system_error {
 public:
  explicit Error(ErrorCode code, const std::string& detail = {});
  explicit Error(std::error_code code, const std::string& detail = {});

  [[nodiscard]] const std::string& detail() const noexcept { return detail_; }

 private:
  std::string detail_;
};

// Explicit error state for API boundaries. Success is cheap and carries no
// heap allocation; failure wraps a standard std::error_code plus optional
// human-readable detail.
class Status {
 public:
  Status() noexcept;
  Status(std::error_code code, std::string detail = {});

  [[nodiscard]] static Status ok() noexcept;
  [[nodiscard]] static Status error(ErrorCode code, std::string detail = {});
  [[nodiscard]] static Status error(std::error_code code, std::string detail = {});

  [[nodiscard]] bool is_ok() const noexcept { return !code_; }
  [[nodiscard]] std::error_code code() const noexcept { return code_; }
  [[nodiscard]] const std::string& message() const noexcept { return message_; }
  [[nodiscard]] std::string to_string() const;

  [[nodiscard]] explicit operator bool() const noexcept { return is_ok(); }

 private:
  std::error_code code_;
  std::string message_;
};

// Converts an exception (typically from std::current_exception()) into Status
// at C API / Node-API boundaries.
[[nodiscard]] Status status_from_exception(std::exception_ptr exception) noexcept;

}  // namespace qoralis::core

namespace std {
template <>
struct is_error_code_enum<qoralis::core::ErrorCode> : true_type {};
}  // namespace std
