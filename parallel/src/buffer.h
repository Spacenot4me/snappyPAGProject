// Memory that is not cleared first, unlike std::vector<char>.
#ifndef PSNAPPY_BUFFER_H_
#define PSNAPPY_BUFFER_H_

#include <cstddef>
#include <memory>
#include <new>
#include <string>

namespace psnappy {

class Buffer {
 public:
  Buffer() = default;
  explicit Buffer(size_t capacity) { Reserve(capacity); }

  // Contents are lost when the buffer grows.
  void Reserve(size_t capacity) {
    if (capacity > capacity_) {
      data_.reset(new char[capacity]);
      capacity_ = capacity;
    }
  }

  char* data() { return data_.get(); }
  const char* data() const { return data_.get(); }

 private:
  std::unique_ptr<char[]> data_;
  size_t capacity_ = 0;
};

// Runs `action` and reports missing memory like any other error.
template <typename Action>
std::string CatchNoMemory(Action action) {
  try {
    return action();
  } catch (const std::bad_alloc&) {
    return "not enough memory";
  }
}

}  // namespace psnappy

#endif  // PSNAPPY_BUFFER_H_
