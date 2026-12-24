// Runs a BatchWorker on batches from disk or from memory and measures it.
#ifndef PSNAPPY_BATCH_SOURCE_H_
#define PSNAPPY_BATCH_SOURCE_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "batch_plan.h"
#include "batch_worker.h"
#include "buffer.h"

namespace psnappy {

// Seconds from an arbitrary start.
double Now();

class BatchSource {
 public:
  BatchSource(const BatchWorker& worker, const BatchPlan& plan)
      : worker_(worker), plan_(plan) {}

  // In-memory mode: loads all batches of `rank` before they are processed.
  // Returns an upper limit for the size of all their results. A read error is
  // reported by Process.
  uint64_t Preload(int rank);

  // Loads (unless preloaded) and converts batch `k`.
  std::string Process(uint64_t k, char* out, size_t* out_size);

  double read_seconds() const { return read_seconds_; }
  double codec_seconds() const { return codec_seconds_; }

 private:
  const BatchWorker& worker_;
  const BatchPlan plan_;
  bool preloaded_ = false;
  std::string preload_error_;
  std::vector<Buffer> batches_;
  Buffer raw_;
  double read_seconds_ = 0;
  double codec_seconds_ = 0;
};

}  // namespace psnappy

#endif  // PSNAPPY_BATCH_SOURCE_H_
