#include <qoralis/core/id.hpp>
#include <qoralis/core/status.hpp>
#include <qoralis/core/version.hpp>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_set>

namespace {
using namespace qoralis::core;

int failures = 0;

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " << #condition << '\n'; \
      ++failures;                                                                           \
    }                                                                                       \
  } while (false)

template <typename F>
bool throws_invalid(F&& function) {
  try {
    function();
  } catch (const std::invalid_argument&) {
    return true;
  } catch (...) {
  }
  return false;
}

void test_status() {
  const Status ok = Status::ok();
  CHECK(ok.is_ok());
  CHECK(static_cast<bool>(ok));
  CHECK(ok.code() == ErrorCode::Ok);
  CHECK(ok.message().empty());
  CHECK(ok.to_string() == "Ok");
  CHECK(error_code_name(ErrorCode::Ok) == "Ok");

  const Status error = Status::error(ErrorCode::CorruptedData, "bad checksum");
  CHECK(!error.is_ok());
  CHECK(!static_cast<bool>(error));
  CHECK(error.code() == ErrorCode::CorruptedData);
  CHECK(error.message() == "bad checksum");
  CHECK(error.to_string() == "CorruptedData: bad checksum");
  CHECK(error_code_name(ErrorCode::CorruptedData) == "CorruptedData");

  const Status empty_message = Status::error(ErrorCode::NotFound);
  CHECK(empty_message.to_string() == "NotFound");

  CHECK(throws_invalid([] { (void)Status::error(ErrorCode::Ok, "invalid"); }));
}

void test_version() {
  CHECK(kVersion.major == 0 && kVersion.minor == 2 && kVersion.patch == 0);
  CHECK(to_string(kVersion) == "0.2.0");
  CHECK(to_string(Version{1, 2, 3}) == "1.2.3");
  CHECK((Version{0, 2, 0} == kVersion));
  CHECK((Version{0, 2, 1} > kVersion));
  CHECK((Version{1, 0, 0} > Version{0, 9, 9}));
  CHECK((Version{0, 1, 0} < kVersion));
}

struct DatasetTag {};
struct NodeTag {};

void test_ids() {
  using DatasetId = Id<DatasetTag>;
  using NodeId = Id<NodeTag, std::uint32_t>;

  const DatasetId empty;
  CHECK(!empty.valid());
  CHECK(!static_cast<bool>(empty));
  CHECK(empty.value() == 0);

  const DatasetId dataset(7);
  CHECK(dataset.valid());
  CHECK(static_cast<bool>(dataset));
  CHECK(dataset.value() == 7);
  CHECK(dataset == DatasetId(7));
  CHECK(dataset != DatasetId(8));
  CHECK(DatasetId(7) < DatasetId(8));
  CHECK(DatasetId(8) > DatasetId(7));

  const NodeId node(3);
  CHECK(node.value() == 3);
  CHECK(node.valid());

  std::unordered_set<DatasetId> set;
  set.insert(DatasetId(1));
  set.insert(DatasetId(2));
  set.insert(DatasetId(1));
  CHECK(set.size() == 2);
  CHECK(set.contains(DatasetId(2)));
  CHECK(!set.contains(DatasetId(3)));

  IdGenerator<DatasetTag> generator;
  CHECK(!generator.current().valid());
  const auto first = generator.next();
  const auto second = generator.next();
  CHECK(first.value() == 1);
  CHECK(second.value() == 2);
  CHECK(generator.current() == second);
  generator.reset();
  CHECK(generator.next().value() == 1);
}

}  // namespace

int main() {
  try {
    test_status();
    test_version();
    test_ids();
  } catch (const std::exception& error) {
    std::cerr << "unexpected exception: " << error.what() << '\n';
    return 1;
  }
  if (failures) {
    std::cerr << failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "qoralis core tests passed\n";
  return 0;
}
