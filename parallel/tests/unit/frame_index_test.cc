#include "frame_index.h"

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "framing.h"

namespace psnappy {
namespace {

struct Result {
  std::string error;
  std::vector<Frame> frames;
};

Result Index(const std::string& file) {
  Result result;
  result.error = IndexFrames(
      file.size(),
      [&file](uint64_t offset, size_t size, char* out) {
        if (offset + size > file.size()) return false;
        std::memcpy(out, file.data() + offset, size);
        return true;
      },
      &result.frames);
  return result;
}

std::string MakeFrame(int type, const std::string& body) {
  std::string frame;
  frame.push_back(static_cast<char>(type));
  frame.push_back(static_cast<char>(body.size()));
  frame.push_back(static_cast<char>(body.size() >> 8));
  frame.push_back(static_cast<char>(body.size() >> 16));
  return frame + body;
}

TEST(IndexFramesTest, FindsDataFramesInOrder) {
  const Result result = Index(StreamHeader() + MakeFrame(0x00, "12345678") +
                              MakeFrame(0x01, std::string(300, 'x')));
  EXPECT_EQ(result.error, "");
  ASSERT_EQ(result.frames.size(), 2u);
  EXPECT_EQ(result.frames[0].offset, 14u);
  EXPECT_EQ(result.frames[0].size, 8u);
  EXPECT_EQ(result.frames[0].type, 0u);
  EXPECT_EQ(result.frames[1].offset, 26u);
  EXPECT_EQ(result.frames[1].size, 300u);
  EXPECT_EQ(result.frames[1].type, 1u);
}

TEST(IndexFramesTest, AcceptsAFileWithoutData) {
  const Result result = Index(StreamHeader());
  EXPECT_EQ(result.error, "");
  EXPECT_TRUE(result.frames.empty());
}

TEST(IndexFramesTest, SkipsPaddingSkippableAndRepeatedIdentifiers) {
  const Result result =
      Index(StreamHeader() + MakeFrame(0xfe, std::string(1000, '\0')) +
            MakeFrame(0x80, "abc") + MakeFrame(0xfd, "") + StreamHeader() +
            MakeFrame(0x01, "12345"));
  EXPECT_EQ(result.error, "");
  ASSERT_EQ(result.frames.size(), 1u);
  EXPECT_EQ(result.frames[0].offset, 10u + 1004 + 7 + 4 + 10 + 4);
}

TEST(IndexFramesTest, RejectsReservedFramesWithTheirPosition) {
  for (int type : {0x02, 0x7f}) {
    EXPECT_EQ(Index(StreamHeader() + MakeFrame(type, "abc")).error,
              "unsupported frame type at byte 10");
  }
}

TEST(IndexFramesTest, RejectsAFileThatIsNotFramed) {
  const std::string error = "not a Snappy framed (.sz) file";
  EXPECT_EQ(Index("").error, error);
  EXPECT_EQ(Index("abc").error, error);
  EXPECT_EQ(Index("This is a text file.").error, error);
  EXPECT_EQ(Index(MakeFrame(0x01, "12345")).error, error);
}

TEST(IndexFramesTest, RejectsAWrongIdentifier) {
  const std::string error = "not a Snappy framed (.sz) file";
  EXPECT_EQ(Index(MakeFrame(0xff, "sNaPpX")).error, error);
  EXPECT_EQ(Index(MakeFrame(0xff, "sNaPpY!")).error, error);
  EXPECT_EQ(Index(StreamHeader() + MakeFrame(0xff, "sNaPpX")).error,
            "invalid stream identifier at byte 10");
  EXPECT_EQ(Index(StreamHeader() + MakeFrame(0xff, "")).error,
            "invalid stream identifier at byte 10");
}

TEST(IndexFramesTest, RejectsCutFiles) {
  const std::string file = StreamHeader() + MakeFrame(0x01, "12345");
  for (size_t size = 11; size < file.size(); ++size) {
    EXPECT_EQ(Index(file.substr(0, size)).error, "incomplete frame at byte 10")
        << size;
  }
}

TEST(IndexFramesTest, ReportsReadErrors) {
  std::vector<Frame> frames;
  const auto fail = [](uint64_t, size_t, char*) { return false; };
  EXPECT_EQ(IndexFrames(100, fail, &frames), "cannot read at byte 0");
}

}  // namespace
}  // namespace psnappy
