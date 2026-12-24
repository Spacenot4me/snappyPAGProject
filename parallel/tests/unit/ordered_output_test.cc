#include "ordered_output.h"

#include <gtest/gtest.h>

#include <deque>
#include <string>
#include <vector>

#include "batch_plan.h"

namespace psnappy {
namespace {

// Ranks that have all results ready. Batch k is the text "<k>".
class FakeRanks {
 public:
  explicit FakeRanks(const BatchPlan& plan) : plan_(plan) {
    results_.resize(static_cast<size_t>(plan.ranks()));
    // Filled from the last rank to the first, so that time gives no order.
    for (int rank = plan.ranks() - 1; rank >= 0; --rank) {
      for (uint64_t k = static_cast<uint64_t>(rank); k < plan.batch_count();
           k += static_cast<uint64_t>(plan.ranks())) {
        Of(rank).push_back("<" + std::to_string(k) + ">");
      }
    }
  }

  std::string Run() {
    return PutInOrder(
        plan_,
        [this](uint64_t k, size_t* size) -> std::string {
          if (k == fail_get_) return "cannot get";
          current_ = Of(plan_.owner(k)).front();
          Of(plan_.owner(k)).pop_front();
          *size = current_.size();
          return "";
        },
        [this](size_t size) -> std::string {
          EXPECT_EQ(size, current_.size());
          if (current_ == fail_put_) return "cannot put";
          output_ += current_;
          return "";
        });
  }

  std::string output_;
  uint64_t fail_get_ = ~uint64_t{0};
  std::string fail_put_;

 private:
  std::deque<std::string>& Of(int rank) {
    return results_[static_cast<size_t>(rank)];
  }

  const BatchPlan plan_;
  std::vector<std::deque<std::string>> results_;
  std::string current_;
};

TEST(PutInOrderTest, KeepsTheOrderOfTheBatches) {
  for (int ranks : {1, 2, 3, 8, 20}) {
    FakeRanks fake(BatchPlan(28, 3, ranks));
    EXPECT_EQ(fake.Run(), "");
    EXPECT_EQ(fake.output_, "<0><1><2><3><4><5><6><7><8><9>") << ranks;
  }
}

TEST(PutInOrderTest, DoesNothingWithoutBatches) {
  FakeRanks fake(BatchPlan(0, 3, 4));
  EXPECT_EQ(fake.Run(), "");
  EXPECT_EQ(fake.output_, "");
}

TEST(PutInOrderTest, StopsAtTheFirstError) {
  FakeRanks get(BatchPlan(28, 3, 4));
  get.fail_get_ = 5;
  EXPECT_EQ(get.Run(), "cannot get");
  EXPECT_EQ(get.output_, "<0><1><2><3><4>");

  FakeRanks put(BatchPlan(28, 3, 4));
  put.fail_put_ = "<2>";
  EXPECT_EQ(put.Run(), "cannot put");
  EXPECT_EQ(put.output_, "<0><1>");
}

}  // namespace
}  // namespace psnappy
