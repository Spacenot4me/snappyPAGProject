// Which rank works on which chunks. See specs.md, section 5.1.
#ifndef PSNAPPY_BATCH_PLAN_H_
#define PSNAPPY_BATCH_PLAN_H_

#include <algorithm>
#include <cstdint>

namespace psnappy {

inline uint64_t ChunkCount(uint64_t file_size, uint32_t chunk_size) {
  return file_size / chunk_size + (file_size % chunk_size != 0);
}

// Neighbouring chunks form a batch, and ranks take batches in turns.
class BatchPlan {
 public:
  BatchPlan(uint64_t chunks, uint32_t batch, int ranks)
      : chunks_(chunks), batch_(batch), ranks_(ranks) {}

  int ranks() const { return ranks_; }
  uint32_t batch() const { return batch_; }
  uint64_t batch_count() const { return ChunkCount(chunks_, batch_); }

  int owner(uint64_t k) const {
    return static_cast<int>(k % static_cast<uint64_t>(ranks_));
  }
  uint64_t first_chunk(uint64_t k) const { return k * batch_; }

  uint32_t chunk_count(uint64_t k) const {
    return static_cast<uint32_t>(
        std::min<uint64_t>(batch_, chunks_ - first_chunk(k)));
  }

  // Chunks in the largest batch.
  uint32_t max_chunk_count() const {
    return static_cast<uint32_t>(std::min<uint64_t>(batch_, chunks_));
  }

  // How many batches the owner of batch `k` has before it.
  uint64_t batches_before(uint64_t k) const {
    return k / static_cast<uint64_t>(ranks_);
  }

  uint64_t chunks_of_rank(int rank) const {
    uint64_t total = 0;
    const uint64_t step = static_cast<uint64_t>(ranks_);
    for (uint64_t k = static_cast<uint64_t>(rank); k < batch_count();
         k += step) {
      total += chunk_count(k);
    }
    return total;
  }

 private:
  uint64_t chunks_;
  uint32_t batch_;
  int ranks_;
};

}  // namespace psnappy

#endif  // PSNAPPY_BATCH_PLAN_H_
