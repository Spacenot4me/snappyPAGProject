#include "batch_plan.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace psnappy {
namespace {

TEST(ChunkCountTest, RoundsUp) {
  EXPECT_EQ(ChunkCount(0, 65536), 0u);
  EXPECT_EQ(ChunkCount(1, 65536), 1u);
  EXPECT_EQ(ChunkCount(65535, 65536), 1u);
  EXPECT_EQ(ChunkCount(65536, 65536), 1u);
  EXPECT_EQ(ChunkCount(65537, 65536), 2u);
  EXPECT_EQ(ChunkCount(uint64_t{5} << 40, 1024), uint64_t{5} << 30);
}

// The example from the slides: 16 chunks, 4 processes, 4 chunks per batch.
TEST(BatchPlanTest, MatchesTheWorkedExample) {
  const BatchPlan plan(16, 4, 4);
  EXPECT_EQ(plan.batch_count(), 4u);
  EXPECT_EQ(plan.owner(1), 1);
  EXPECT_EQ(plan.first_chunk(1), 4u);
  EXPECT_EQ(plan.chunk_count(1), 4u);
}

TEST(BatchPlanTest, GivesEveryChunkToOneRankInTurns) {
  for (uint64_t chunks : {0, 1, 2, 7, 16, 17, 100}) {
    for (uint32_t batch : {1, 3, 16, 200}) {
      for (int ranks : {1, 2, 3, 8}) {
        const BatchPlan plan(chunks, batch, ranks);
        uint64_t next = 0;
        std::vector<uint64_t> per_rank(static_cast<size_t>(ranks));
        for (uint64_t k = 0; k < plan.batch_count(); ++k) {
          ASSERT_EQ(plan.owner(k), static_cast<int>(k % ranks));
          ASSERT_EQ(plan.first_chunk(k), next);
          ASSERT_GE(plan.chunk_count(k), 1u);
          ASSERT_LE(plan.chunk_count(k), batch);
          next += plan.chunk_count(k);
          per_rank[static_cast<size_t>(plan.owner(k))] += plan.chunk_count(k);
        }
        ASSERT_EQ(next, chunks);
        for (int r = 0; r < ranks; ++r) {
          ASSERT_EQ(plan.chunks_of_rank(r), per_rank[static_cast<size_t>(r)])
              << chunks << " chunks, batch " << batch << ", rank " << r << "/"
              << ranks;
        }
      }
    }
  }
}

}  // namespace
}  // namespace psnappy
