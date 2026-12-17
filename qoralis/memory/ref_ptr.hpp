#pragma once

#include <atomic>
#include <cstddef>
#include <type_traits>
#include <utility>

namespace qoralis::memory {

// Base class for objects managed by intrusive reference counting.
//
// Objects start with a zero reference count. Use ref_ptr<T>(new T(...)) or
// make_ref<T>(...) to establish the first owning reference.
class RefCounted {
 public:
  RefCounted() noexcept = default;
  RefCounted(const RefCounted&) = delete;
  RefCounted& operator=(const RefCounted&) = delete;
  RefCounted(RefCounted&&) = delete;
  RefCounted& operator=(RefCounted&&) = delete;

  void retain() const noexcept { ref_count_.fetch_add(1, std::memory_order_relaxed); }

  void release() const noexcept {
    if (ref_count_.fetch_sub(1, std::memory_order_acq_rel) == 1)
      const_cast<RefCounted*>(this)->destroy();
  }

  [[nodiscard]] std::size_t use_count() const noexcept {
    return ref_count_.load(std::memory_order_acquire);
  }

 protected:
  virtual ~RefCounted() = default;

  // Override in allocator-backed or specially reclaimed objects. The default
  // destroys the object with delete.
  virtual void destroy() noexcept { delete this; }

 private:
  mutable std::atomic<std::size_t> ref_count_{0};
};

// Intrusive smart pointer with shared ownership.
//
// The reference count lives inside the managed object, so creating a ref_ptr
// does not allocate a separate control block. T must publicly derive from
// RefCounted.
template <typename T>
class ref_ptr {
  static_assert(std::is_base_of_v<RefCounted, T> && std::is_convertible_v<T*, RefCounted*>,
                "ref_ptr<T> requires T to publicly derive from RefCounted");

 public:
  using element_type = T;

  ref_ptr() noexcept = default;
  ref_ptr(std::nullptr_t) noexcept {}

  // Acquires a reference to ptr. If ptr was freshly created, this establishes
  // its first owning reference.
  explicit ref_ptr(T* ptr) noexcept : ptr_(ptr) {
    if (ptr_) ptr_->retain();
  }

  ref_ptr(const ref_ptr& other) noexcept : ptr_(other.ptr_) {
    if (ptr_) ptr_->retain();
  }

  ref_ptr(ref_ptr&& other) noexcept : ptr_(other.take()) {}

  template <typename U, std::enable_if_t<std::is_convertible_v<U*, T*>, int> = 0>
  ref_ptr(const ref_ptr<U>& other) noexcept : ptr_(other.get()) {
    if (ptr_) ptr_->retain();
  }

  template <typename U, std::enable_if_t<std::is_convertible_v<U*, T*>, int> = 0>
  ref_ptr(ref_ptr<U>&& other) noexcept : ptr_(other.take()) {}

  ~ref_ptr() { reset(); }

  ref_ptr& operator=(const ref_ptr& other) noexcept {
    if (this != &other) {
      ref_ptr(other).swap(*this);
    }
    return *this;
  }

  ref_ptr& operator=(ref_ptr&& other) noexcept {
    if (this != &other) {
      reset();
      ptr_ = other.take();
    }
    return *this;
  }

  template <typename U, std::enable_if_t<std::is_convertible_v<U*, T*>, int> = 0>
  ref_ptr& operator=(const ref_ptr<U>& other) noexcept {
    ref_ptr(other).swap(*this);
    return *this;
  }

  template <typename U, std::enable_if_t<std::is_convertible_v<U*, T*>, int> = 0>
  ref_ptr& operator=(ref_ptr<U>&& other) noexcept {
    reset();
    ptr_ = other.take();
    return *this;
  }

  ref_ptr& operator=(std::nullptr_t) noexcept {
    reset();
    return *this;
  }

  void reset() noexcept {
    if (ptr_) {
      T* ptr = ptr_;
      ptr_ = nullptr;
      ptr->release();
    }
  }

  void reset(T* ptr) noexcept {
    ref_ptr(ptr).swap(*this);
  }

  void swap(ref_ptr& other) noexcept { std::swap(ptr_, other.ptr_); }

  [[nodiscard]] T* get() const noexcept { return ptr_; }
  [[nodiscard]] T& operator*() const noexcept { return *ptr_; }
  [[nodiscard]] T* operator->() const noexcept { return ptr_; }
  [[nodiscard]] explicit operator bool() const noexcept { return ptr_ != nullptr; }

  [[nodiscard]] std::size_t use_count() const noexcept {
    return ptr_ ? ptr_->use_count() : 0;
  }

 private:
  template <typename>
  friend class ref_ptr;

  T* take() noexcept {
    T* ptr = ptr_;
    ptr_ = nullptr;
    return ptr;
  }

  T* ptr_ = nullptr;
};

// Creates a new object and returns the first owning ref_ptr.
template <typename T, typename... Args,
          std::enable_if_t<std::is_base_of_v<RefCounted, T> && std::is_convertible_v<T*, RefCounted*>, int> = 0>
[[nodiscard]] ref_ptr<T> make_ref(Args&&... args) {
  return ref_ptr<T>(new T(std::forward<Args>(args)...));
}

template <typename T>
void swap(ref_ptr<T>& a, ref_ptr<T>& b) noexcept {
  a.swap(b);
}

template <typename T, typename U>
[[nodiscard]] bool operator==(const ref_ptr<T>& a, const ref_ptr<U>& b) noexcept {
  return a.get() == b.get();
}

template <typename T, typename U>
[[nodiscard]] bool operator!=(const ref_ptr<T>& a, const ref_ptr<U>& b) noexcept {
  return a.get() != b.get();
}

template <typename T>
[[nodiscard]] bool operator==(std::nullptr_t, const ref_ptr<T>& p) noexcept {
  return p.get() == nullptr;
}

template <typename T>
[[nodiscard]] bool operator!=(std::nullptr_t, const ref_ptr<T>& p) noexcept {
  return p.get() != nullptr;
}

template <typename T>
[[nodiscard]] bool operator==(const ref_ptr<T>& p, std::nullptr_t) noexcept {
  return p.get() == nullptr;
}

template <typename T>
[[nodiscard]] bool operator!=(const ref_ptr<T>& p, std::nullptr_t) noexcept {
  return p.get() != nullptr;
}

}  // namespace qoralis::memory
