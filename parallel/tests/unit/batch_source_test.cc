#include "batch_source.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "batch_plan.h"
#include "batch_worker.h"
#include "file_io.h"
#include "frame_index.h"
#include "framing.h"

namespace psnappy {
namespace {

namespace fs = std::filesystem;

constexpr uint32_t kChunk = 1000;
constexpr uint32_t kBatch = 3;
constexpr int kRanks = 4;

// Runs all ranks one after another, without MPI.
class BatchSourceTest : public testing::TestWithParam<bool> {
 protected:
  void SetUp() override {
    std::string name = (fs::temp_directory_path() / "psnappy-XXXXXX").string();
    ASSERT_NE(mkdtemp(&name[0]), nullptr);
    folder_ = name;
    for (int i = 0; original_.size() < 40 * kChunk + 7; ++i) {
      original_ += "line " + std::to_string(i * i) + "\n";
    }
  }
  void TearDown() override { fs::remove_all(folder_); }

  std::string Save(const std::string& name, const std::string& data) {
    const fs::path path = folder_ / name;
    std::ofstream(path, std::ios::binary) << data;
    return path.string();
  }

  // Puts the batches of all ranks together, the last rank first.
  std::string ProcessAll(const BatchWorker& worker, const BatchPlan& plan) {
    std::vector<std::string> results(plan.batch_count());
    for (int rank = plan.ranks() - 1; rank >= 0; --rank) {
      BatchSource source(worker, plan);
      const uint64_t limit = GetParam() ? source.Preload(rank) : 0;
      uint64_t total = 0;
      for (uint64_t k = static_cast<uint64_t>(rank); k < plan.batch_count();
           k += static_cast<uint64_t>(plan.ranks())) {
        std::string out(worker.max_result(), '\0');
        size_t size = 0;
        EXPECT_EQ(source.Process(k, &out[0], &size), "");
        results[k] = out.substr(0, size);
        total += size;
      }
      if (GetParam()) {
        EXPECT_LE(total, limit);
      }
    }
    std::string all;
    for (const std::string& result : results) all += result;
    return all;
  }

  fs::path folder_;
  std::string original_;
};

TEST_P(BatchSourceTest, RoundTrip) {
  InputFile input;
  ASSERT_EQ(input.Open(Save("input", original_)), "");
  const BatchPlan plan(ChunkCount(original_.size(), kChunk), kBatch, kRanks);
  const Compressor compressor(input, original_.size(), plan, kChunk);
  const std::string packed = StreamHeader() + ProcessAll(compressor, plan);

  std::vector<Frame> frames;
  ASSERT_EQ(IndexFrames(
                packed.size(),
                [&packed](uint64_t offset, size_t size, char* out) {
                  packed.copy(out, size, offset);
                  return true;
                },
                &frames),
            "");
  ASSERT_EQ(frames.size(), 41u);
  InputFile packed_input;
  ASSERT_EQ(packed_input.Open(Save("packed", packed)), "");
  const BatchPlan one_rank(frames.size(), kBatch, 1);
  const Decompressor decompressor(packed_input, one_rank, frames);
  EXPECT_EQ(ProcessAll(decompressor, one_rank), original_);
}

TEST_P(BatchSourceTest, ReportsAReadError) {
  InputFile input;
  const std::string path = Save("input", original_);
  ASSERT_EQ(input.Open(path), "");
  const BatchPlan plan(ChunkCount(original_.size(), kChunk), kBatch, 1);
  const Compressor compressor(input, original_.size(), plan, kChunk);
  fs::resize_file(path, 5 * kChunk);
  BatchSource source(compressor, plan);
  if (GetParam()) source.Preload(0);
  std::string error;
  for (uint64_t k = 0; error.empty() && k < plan.batch_count(); ++k) {
    std::string out(compressor.max_result(), '\0');
    size_t size = 0;
    error = source.Process(k, &out[0], &size);
  }
  EXPECT_NE(error.find("became shorter"), std::string::npos) << error;
}

INSTANTIATE_TEST_SUITE_P(Modes, BatchSourceTest, testing::Bool(),
                         [](const auto& mode) {
                           return mode.param ? "InMemory" : "FromFile";
                         });

}  // namespace
}  // namespace psnappy
