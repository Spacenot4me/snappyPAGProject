#include "batch_source.h"

#include <chrono>

namespace psnappy {

double Now() {
  return std::chrono::duration<double>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

uint64_t BatchSource::Preload(int rank) {
  uint64_t limit = 0;
  preloaded_ = true;
  for (uint64_t k = static_cast<uint64_t>(rank); k < plan_.batch_count();
       k += static_cast<uint64_t>(plan_.ranks())) {
    batches_.emplace_back();
    preload_error_ =
        CatchNoMemory([&] { return worker_.Load(k, &batches_.back()); });
    if (!preload_error_.empty()) return 0;
    limit += worker_.ResultLimit(k, batches_.back());
  }
  return limit;
}

std::string BatchSource::Process(uint64_t k, char* out, size_t* out_size) {
  if (!preload_error_.empty()) return preload_error_;
  const Buffer* raw = &raw_;
  if (preloaded_) {
    raw = &batches_[plan_.batches_before(k)];
  } else {
    const double start = Now();
    std::string error = CatchNoMemory([&] { return worker_.Load(k, &raw_); });
    read_seconds_ += Now() - start;
    if (!error.empty()) return error;
  }
  const double start = Now();
  std::string error = worker_.Convert(k, *raw, out, out_size);
  codec_seconds_ += Now() - start;
  return error;
}

}  // namespace psnappy
