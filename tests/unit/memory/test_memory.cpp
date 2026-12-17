#include <qoralis/memory/allocator.hpp>
#include <qoralis/memory/buffer.hpp>
#include <qoralis/memory/buffer_view.hpp>
#include <qoralis/memory/ref_ptr.hpp>

#include <qoralis/core/status.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace qoralis;
using namespace qoralis::memory;

int failures = 0;

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " << #condition << '\n'; \
      ++failures;                                                                           \
    }                                                                                       \
  } while (false)

template <typename F>
bool throws_code(F&& function, core::ErrorCode expected) {
  try {
    function();
  } catch (const core::Error& error) {
    return error.code() == expected;
  } catch (...) {
  }
  return false;
}

struct Tracked : RefCounted {
  explicit Tracked(int* destroyed) : destroyed_(destroyed) {}
  ~Tracked() override { ++*destroyed_; }

  int value = 7;

 private:
  int* destroyed_;
};

struct AtomicTracked : RefCounted {
  explicit AtomicTracked(std::atomic<int>& destroyed) : destroyed_(destroyed) {}
  ~AtomicTracked() override { destroyed_.fetch_add(1, std::memory_order_acq_rel); }

 private:
  std::atomic<int>& destroyed_;
};

struct CustomDestroyed : RefCounted {
  CustomDestroyed(int* destroyed, int* destroy_calls) : destroyed_(destroyed), destroy_calls_(destroy_calls) {}
  ~CustomDestroyed() override { ++*destroyed_; }

 protected:
  void destroy() noexcept override {
    ++*destroy_calls_;
    delete this;
  }

 private:
  int* destroyed_;
  int* destroy_calls_;
};

void test_ref_ptr() {
  int destroyed = 0;
  {
    auto first = make_ref<Tracked>(&destroyed);
    CHECK(first.use_count() == 1);
    CHECK(static_cast<bool>(first));
    CHECK(first != nullptr);
    CHECK(!(first == nullptr));
    CHECK(first->value == 7);
    CHECK((*first).value == 7);

    auto second = first;
    CHECK(first.use_count() == 2);

    ref_ptr<RefCounted> base = first;
    CHECK(first.use_count() == 3);

    ref_ptr<Tracked> moved(std::move(second));
    CHECK(!second);
    CHECK(moved.get() == first.get());
    CHECK(first.use_count() == 3);

    moved.reset();
    CHECK(first.use_count() == 2);
    first.reset();
    CHECK(base.use_count() == 1);
    CHECK(destroyed == 0);
    base.reset();
    CHECK(destroyed == 1);
  }
  CHECK(destroyed == 1);

  destroyed = 0;
  {
    auto* raw = new Tracked(&destroyed);
    ref_ptr<Tracked> owner(raw);
    CHECK(owner.use_count() == 1);
    CHECK(owner.get() == raw);
  }
  CHECK(destroyed == 1);

  destroyed = 0;
  {
    ref_ptr<Tracked> owner = make_ref<Tracked>(&destroyed);
    auto* replacement = new Tracked(&destroyed);
    owner.reset(replacement);
    CHECK(owner.get() == replacement);
    CHECK(owner.use_count() == 1);
    CHECK(destroyed == 1);
  }
  CHECK(destroyed == 2);

  destroyed = 0;
  {
    auto a = make_ref<Tracked>(&destroyed);
    auto b = a;
    ref_ptr<Tracked> empty;
    ref_ptr<Tracked> null_value(nullptr);
    CHECK(a == b);
    CHECK(a != empty);
    CHECK(empty == nullptr);
    CHECK(nullptr == empty);
    CHECK(!(a == nullptr));
    CHECK(null_value == nullptr);
    swap(a, empty);
    CHECK(!a);
    CHECK(empty == b);
  }
  CHECK(destroyed == 1);

  int destroy_calls = 0;
  destroyed = 0;
  {
    auto custom = make_ref<CustomDestroyed>(&destroyed, &destroy_calls);
    CHECK(custom.use_count() == 1);
    custom.reset();
    CHECK(destroyed == 1);
    CHECK(destroy_calls == 1);
  }
}

void test_ref_ptr_threading() {
  std::atomic<int> destroyed{0};
  auto shared = make_ref<AtomicTracked>(destroyed);
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&shared] {
      for (int i = 0; i < 10000; ++i) {
        auto copy = shared;
        (void)copy;
      }
    });
  }
  for (auto& thread : threads) thread.join();
  CHECK(shared.use_count() == 1);
  CHECK(destroyed.load(std::memory_order_acquire) == 0);
  shared.reset();
  CHECK(destroyed.load(std::memory_order_acquire) == 1);
}

class TrackingAllocator final : public Allocator {
 public:
  struct Stats {
    std::size_t allocations = 0;
    std::size_t deallocations = 0;
    std::size_t outstanding_bytes = 0;
  };

  void* allocate(std::size_t bytes, std::size_t alignment) override {
    void* memory = system_.allocate(bytes, alignment);
    ++stats_.allocations;
    stats_.outstanding_bytes += bytes;
    return memory;
  }

  void deallocate(void* memory, std::size_t bytes, std::size_t alignment) noexcept override {
    if (memory) {
      ++stats_.deallocations;
      stats_.outstanding_bytes -= bytes;
    }
    system_.deallocate(memory, bytes, alignment);
  }

  [[nodiscard]] const Stats& stats() const noexcept { return stats_; }

 private:
  SystemAllocator system_;
  Stats stats_;
};

void test_allocator() {
  SystemAllocator allocator;
  void* memory = allocator.allocate(128, 64);
  CHECK(memory != nullptr);
  CHECK(reinterpret_cast<std::uintptr_t>(memory) % 64 == 0);
  allocator.deallocate(memory, 128, 64);
  allocator.deallocate(nullptr, 16, 8);

  CHECK(throws_code([&] { (void)allocator.allocate(16, 0); }, core::ErrorCode::InvalidArgument));
  CHECK(throws_code([&] { (void)allocator.allocate(16, 3); }, core::ErrorCode::InvalidArgument));
  CHECK(throws_code([&] { (void)allocator.allocate(0, 8); }, core::ErrorCode::InvalidArgument));

  auto& default_alloc = default_allocator();
  void* default_memory = default_alloc.allocate(32, 16);
  CHECK(reinterpret_cast<std::uintptr_t>(default_memory) % 16 == 0);
  default_alloc.deallocate(default_memory, 32, 16);
}

void test_buffer() {
  Buffer empty;
  CHECK(empty.empty());
  CHECK(empty.data() == nullptr);
  CHECK(empty.capacity() == 0);
  CHECK(empty.view().empty());

  CHECK(throws_code([] {
    Buffer invalid(8, 3);
  }, core::ErrorCode::InvalidArgument));

  TrackingAllocator allocator;
  {
    Buffer no_storage(0, 64, &allocator);
    CHECK(no_storage.empty());
    CHECK(no_storage.data() == nullptr);
    CHECK(no_storage.alignment() == 64);
  }
  CHECK(allocator.stats().allocations == 0);

  {
    Buffer original(4, 16, &allocator);
    original.bytes()[0] = std::byte{0x42};
    Buffer copy = original.clone();
    CHECK(copy.size() == 4);
    CHECK(copy.alignment() == 16);
    CHECK(copy.data() != original.data());
    CHECK(copy.bytes()[0] == std::byte{0x42});
    copy.bytes()[1] = std::byte{0x7};
    CHECK(original.bytes()[1] == std::byte{0});
  }
  CHECK(allocator.stats().outstanding_bytes == 0);

  {
    Buffer buffer(16, 64, &allocator);
    CHECK(buffer.size() == 16);
    CHECK(buffer.capacity() == 16);
    CHECK(buffer.alignment() == 64);
    CHECK(!buffer.empty());
    CHECK(reinterpret_cast<std::uintptr_t>(buffer.data()) % 64 == 0);

    for (auto byte : buffer.bytes()) CHECK(byte == std::byte{0});
    buffer.bytes()[0] = std::byte{0x11};
    buffer.bytes()[15] = std::byte{0x7f};

    BufferView view = buffer.view();
    CHECK(view.size() == 16);
    CHECK(view.bytes()[15] == std::byte{0x7f});
    view.bytes()[1] = std::byte{0x22};

    const Buffer& const_buffer = buffer;
    ConstBufferView const_view = const_buffer.view();
    CHECK(const_view.size() == 16);
    CHECK(const_view.bytes()[0] == std::byte{0x11});
    CHECK(const_view.bytes()[1] == std::byte{0x22});

    buffer.resize(24);
    CHECK(buffer.size() == 24);
    CHECK(buffer.bytes()[0] == std::byte{0x11});
    CHECK(buffer.bytes()[15] == std::byte{0x7f});
    for (std::size_t i = 16; i < 24; ++i) CHECK(buffer.bytes()[i] == std::byte{0});

    const auto capacity = buffer.capacity();
    buffer.resize(8);
    CHECK(buffer.size() == 8);
    CHECK(buffer.capacity() == capacity);
    CHECK(buffer.bytes()[0] == std::byte{0x11});

    buffer.clear();
    CHECK(buffer.empty());
    CHECK(buffer.capacity() == capacity);

    buffer.reserve(128);
    CHECK(buffer.capacity() >= 128);
    CHECK(buffer.size() == 0);
    CHECK(allocator.stats().outstanding_bytes > 0);
  }
  CHECK(allocator.stats().outstanding_bytes == 0);
  CHECK(allocator.stats().allocations == allocator.stats().deallocations);

  TrackingAllocator move_allocator;
  {
    Buffer source(8, 32, &move_allocator);
    const auto* data = source.data();
    Buffer target(std::move(source));
    CHECK(source.empty());
    CHECK(source.data() == nullptr);
    CHECK(source.capacity() == 0);
    CHECK(target.data() == data);
    CHECK(target.size() == 8);

    Buffer assigned;
    assigned = std::move(target);
    CHECK(target.empty());
    CHECK(target.data() == nullptr);
    CHECK(assigned.data() == data);
    CHECK(assigned.size() == 8);

    Buffer other;
    swap(assigned, other);
    CHECK(assigned.empty());
    CHECK(other.data() == data);
  }
  CHECK(move_allocator.stats().outstanding_bytes == 0);
  CHECK(move_allocator.stats().allocations == move_allocator.stats().deallocations);
}

}  // namespace

int main() {
  try {
    test_ref_ptr();
    test_ref_ptr_threading();
    test_allocator();
    test_buffer();
  } catch (const std::exception& error) {
    std::cerr << "unexpected exception: " << error.what() << '\n';
    return 1;
  }
  if (failures) {
    std::cerr << failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "qoralis memory tests passed\n";
  return 0;
}
