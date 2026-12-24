// Turns one batch of the input file into one batch of the output file.
#ifndef PSNAPPY_BATCH_WORKER_H_
#define PSNAPPY_BATCH_WORKER_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "batch_plan.h"
#include "buffer.h"
#include "file_io.h"
#include "frame_index.h"

namespace psnappy {

// Load and Convert return what went wrong, or an empty string.
class BatchWorker {
 public:
  virtual ~BatchWorker() = default;

  // Reads batch `k` of the input file.
  virtual std::string Load(uint64_t k, Buffer* raw) const = 0;

  // Compresses or decompresses a loaded batch. `out` has room for max_result()
  // bytes, even if the result is smaller.
  virtual std::string Convert(uint64_t k, const Buffer& raw, char* out,
                              size_t* out_size) const = 0;
  virtual size_t max_result() const = 0;

  // An upper limit for the size of the result of a loaded batch.
  virtual uint64_t ResultLimit(uint64_t k, const Buffer& raw) const = 0;
};

class Compressor : public BatchWorker {
 public:
  Compressor(const InputFile& input, uint64_t file_size, const BatchPlan& plan,
             uint32_t chunk_size);
  std::string Load(uint64_t k, Buffer* raw) const override;
  std::string Convert(uint64_t k, const Buffer& raw, char* out,
                      size_t* out_size) const override;
  size_t max_result() const override;
  uint64_t ResultLimit(uint64_t k, const Buffer& raw) const override;

 private:
  uint64_t Offset(uint64_t k) const;
  size_t Bytes(uint64_t k) const;

  const InputFile& input_;
  const uint64_t file_size_;
  const BatchPlan plan_;
  const uint32_t chunk_size_;
};

class Decompressor : public BatchWorker {
 public:
  // `frames` are the frames of all batches of this rank, in order.
  Decompressor(const InputFile& input, const BatchPlan& plan,
               std::vector<Frame> frames);
  std::string Load(uint64_t k, Buffer* raw) const override;
  std::string Convert(uint64_t k, const Buffer& raw, char* out,
                      size_t* out_size) const override;
  size_t max_result() const override;
  uint64_t ResultLimit(uint64_t k, const Buffer& raw) const override;

 private:
  const Frame* Begin(uint64_t k) const;
  const Frame* End(uint64_t k) const;

  const InputFile& input_;
  const BatchPlan plan_;
  const std::vector<Frame> frames_;
};

}  // namespace psnappy

#endif  // PSNAPPY_BATCH_WORKER_H_
