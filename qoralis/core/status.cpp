#include "qoralis/core/status.hpp"

#include <filesystem>
#include <new>
#include <stdexcept>
#include <utility>

namespace qoralis::core {
namespace {
class QoralisErrorCategory final : public std::error_category {
 public:
  [[nodiscard]] const char* name() const noexcept override { return "qoralis"; }

  [[nodiscard]] std::string message(int value) const override {
    return std::string(error_code_name(static_cast<ErrorCode>(value)));
  }
};
}  // namespace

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

const std::error_category& error_category() noexcept {
  static const QoralisErrorCategory category;
  return category;
}

std::error_code make_error_code(ErrorCode code) noexcept {
  return {static_cast<int>(code), error_category()};
}

Error::Error(ErrorCode code, const std::string& detail)
    : std::system_error(make_error_code(code), detail), detail_(detail) {}

Error::Error(std::error_code code, const std::string& detail)
    : std::system_error(code, detail), detail_(detail) {}

Status::Status() noexcept : code_(make_error_code(ErrorCode::Ok)) {}

Status::Status(std::error_code code, std::string detail) : code_(code), message_(std::move(detail)) {}

Status Status::ok() noexcept { return Status(); }

Status Status::error(ErrorCode code, std::string detail) {
  if (code == ErrorCode::Ok) throw Error(ErrorCode::InvalidArgument, "Status::error requires a non-Ok error code");
  return Status(make_error_code(code), std::move(detail));
}

Status Status::error(std::error_code code, std::string detail) {
  if (!code) throw Error(ErrorCode::InvalidArgument, "Status::error requires a non-ok error code");
  return Status(code, std::move(detail));
}

std::string Status::to_string() const {
  if (is_ok()) return "Ok";
  std::string result = code_.message();
  if (!message_.empty()) {
    result += ": ";
    result += message_;
  }
  return result;
}

Status status_from_exception(std::exception_ptr exception) noexcept {
  if (!exception) return Status::ok();
  try {
    std::rethrow_exception(exception);
  } catch (const Error& error) {
    return Status(error.code(), error.detail());
  } catch (const std::filesystem::filesystem_error& error) {
    return Status::error(ErrorCode::IoError, error.what());
  } catch (const std::bad_alloc& error) {
    return Status::error(ErrorCode::OutOfMemory, error.what());
  } catch (const std::invalid_argument& error) {
    return Status::error(ErrorCode::InvalidArgument, error.what());
  } catch (const std::out_of_range& error) {
    return Status::error(ErrorCode::OutOfRange, error.what());
  } catch (const std::system_error& error) {
    return Status(error.code(), error.what());
  } catch (const std::exception& error) {
    return Status::error(ErrorCode::InternalError, error.what());
  } catch (...) {
    return Status::error(ErrorCode::InternalError, "unknown exception");
  }
}

}  // namespace qoralis::core
