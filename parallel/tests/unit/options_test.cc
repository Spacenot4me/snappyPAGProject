#include "options.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace psnappy {
namespace {

struct Parsed {
  std::string error;
  Options options;
};

Parsed Parse(const std::vector<std::string>& args) {
  Parsed parsed;
  parsed.error = ParseOptions(args, &parsed.options);
  return parsed;
}

TEST(OptionsTest, HasTheSpecifiedDefaults) {
  const Parsed p = Parse({"compress", "in", "out"});
  EXPECT_EQ(p.error, "");
  EXPECT_TRUE(p.options.compress);
  EXPECT_EQ(p.options.input, "in");
  EXPECT_EQ(p.options.output, "out");
  EXPECT_EQ(p.options.chunk_size, 65536u);
  EXPECT_EQ(p.options.batch, 16u);
  EXPECT_FALSE(p.options.force);
  EXPECT_FALSE(p.options.in_memory);
}

TEST(OptionsTest, ReadsEveryOption) {
  const Parsed p = Parse({"compress", "--chunk-size", "16", "in", "--batch",
                          "4096", "out", "--force", "--in-memory"});
  EXPECT_EQ(p.error, "");
  EXPECT_EQ(p.options.chunk_size, 16384u);
  EXPECT_EQ(p.options.batch, 4096u);
  EXPECT_TRUE(p.options.force);
  EXPECT_TRUE(p.options.in_memory);
  EXPECT_EQ(p.options.input, "in");
  EXPECT_EQ(p.options.output, "out");
}

TEST(OptionsTest, ReadsDecompress) {
  const Parsed p = Parse({"decompress", "in", "out", "--batch", "1"});
  EXPECT_EQ(p.error, "");
  EXPECT_FALSE(p.options.compress);
  EXPECT_EQ(p.options.batch, 1u);
}

TEST(OptionsTest, RejectsInvalidChunkSizes) {
  for (const char* value : {"0", "65", "-1", "+1", "abc", "16k", "1.5", "",
                            " 16", "99999999999999999999"}) {
    EXPECT_EQ(Parse({"compress", "in", "out", "--chunk-size", value}).error,
              "--chunk-size must be a whole number from 1 to 64")
        << value;
  }
  EXPECT_EQ(Parse({"compress", "in", "out", "--chunk-size"}).error,
            "--chunk-size must be a whole number from 1 to 64");
}

TEST(OptionsTest, RejectsInvalidBatches) {
  for (const char* value : {"0", "4097", "-1", "abc", ""}) {
    EXPECT_EQ(Parse({"compress", "in", "out", "--batch", value}).error,
              "--batch must be a whole number from 1 to 4096")
        << value;
  }
}

TEST(OptionsTest, RejectsChunkSizeWhenDecompressing) {
  EXPECT_EQ(Parse({"decompress", "in", "out", "--chunk-size", "64"}).error,
            "--chunk-size only applies to compress");
}

TEST(OptionsTest, RejectsIncompleteOrUnknownCommands) {
  EXPECT_NE(Parse({}).error, "");
  EXPECT_NE(Parse({"compress"}).error, "");
  EXPECT_NE(Parse({"compress", "in"}).error, "");
  EXPECT_NE(Parse({"compress", "in", "out", "extra"}).error, "");
  EXPECT_EQ(Parse({"shrink", "in", "out"}).error,
            "unknown operation 'shrink', use compress or decompress");
  EXPECT_EQ(Parse({"compress", "in", "out", "--fast"}).error,
            "unknown option '--fast'");
}

TEST(OptionsTest, TakesNamesThatStartWithADashAfterADoubleDash) {
  const Parsed p = Parse({"compress", "--force", "--", "-in", "--out"});
  EXPECT_EQ(p.error, "");
  EXPECT_EQ(p.options.input, "-in");
  EXPECT_EQ(p.options.output, "--out");
}

}  // namespace
}  // namespace psnappy
