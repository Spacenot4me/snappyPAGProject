// Memory for a batch must not depend on a size that a damaged file claims.
#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "frame_index.h"
#include "framing.h"

namespace psnappy {
namespace {

std::string IndexOneFrame(int type, size_t size) {
  std::string file = StreamHeader();
  file.push_back(static_cast<char>(type));
  for (int i = 0; i < 3; ++i) file.push_back(static_cast<char>(size >> 8 * i));
  file.append(size, '\0');
  std::vector<Frame> frames;
  return IndexFrames(
      file.size(),
      [&file](uint64_t offset, size_t length, char* out) {
        std::memcpy(out, file.data() + offset, length);
        return true;
      },
      &frames);
}

TEST(FrameSizeLimitTest, RejectsDataFramesThatNoChunkNeeds) {
  const size_t largest = MaxFrameSize(kMaxChunkSize) - kFrameHeaderSize;
  for (const int type : {kCompressedFrame, kUncompressedFrame}) {
    EXPECT_EQ(IndexOneFrame(type, largest), "");
    EXPECT_EQ(IndexOneFrame(type, largest + 1),
              "frame is too large at byte 10");
    EXPECT_EQ(IndexOneFrame(type, 0xffffff), "frame is too large at byte 10");
  }
}

TEST(FrameSizeLimitTest, SkipsLargePadding) {
  EXPECT_EQ(IndexOneFrame(0xfe, 0xffffff), "");
}

}  // namespace
}  // namespace psnappy
