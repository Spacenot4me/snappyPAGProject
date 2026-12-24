// Turns one batch of the input file into one batch of the output file.
#ifndef PSNAPPY_BATCH_WORKER_H_
#define PSNAPPY_BATCH_WORKER_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "batch_plan.h"
#include "file_io.h"
#include "frame_index.h"

namespace psnappy {

class BatchWorker {
 public:
  virtual ~BatchWorker() = default;

  // Room for the largest result.
  virtual size_t max_result() const = 0;

  // Reads batch `k` and writes its result to `out`. Returns what went wrong, or
  // an empty string.
  virtual std::string Process(uint64_t k, char* out, size_t* out_size) = 0;
};

class Compressor : public BatchWorker {
 public:
  Compressor(const InputFile& input, uint64_t file_size, const BatchPlan& plan,
             uint32_t chunk_size);
  size_t max_result() const override;
  std::string Process(uint64_t k, char* out, size_t* out_size) override;

 private:
  const InputFile& input_;
  const uint64_t file_size_;
  const BatchPlan plan_;
  const uint32_t chunk_size_;
  const std::unique_ptr<char[]> raw_;
};

class Decompressor : public BatchWorker {
 public:
  // `frames` are the frames of all batches of this rank, in order.
  Decompressor(const InputFile& input, const BatchPlan& plan,
               std::vector<Frame> frames);
  size_t max_result() const override;
  std::string Process(uint64_t k, char* out, size_t* out_size) override;

 private:
  std::string Read(const Frame* begin, const Frame* end);

  const InputFile& input_;
  const BatchPlan plan_;
  const std::vector<Frame> frames_;
  std::vector<char> raw_;
};

}  // namespace psnappy

#endif  // PSNAPPY_BATCH_WORKER_H_
