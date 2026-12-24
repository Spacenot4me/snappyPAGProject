// Rare problems with files that must not look like a success.
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "file_io.h"
#include "framing.h"

namespace psnappy {
namespace {

namespace fs = std::filesystem;

TEST(FileErrorsTest, RejectsAFileThatHidesItsSize) {
  InputFile input;
  EXPECT_NE(input.Open("/proc/self/status").find("size"), std::string::npos);
}

TEST(FileErrorsTest, ReportsAFailedRename) {
  std::string folder = (fs::temp_directory_path() / "psnappy-XXXXXX").string();
  ASSERT_NE(mkdtemp(&folder[0]), nullptr);
  std::ofstream(folder + "/input") << "data";
  {
    InputFile input;
    ASSERT_EQ(input.Open(folder + "/input"), "");
    OutputFile output;
    ASSERT_EQ(output.Open(folder + "/output", input, true), "");
    ASSERT_EQ(output.Write("new", 3), "");
    ASSERT_EQ(output.Close(), "");
    fs::create_directory(folder + "/output");
    EXPECT_NE(output.Finish().find("cannot create"), std::string::npos);
  }
  EXPECT_EQ(std::distance(fs::directory_iterator(folder), {}), 2);
  fs::remove_all(folder);
}

// Compression must save one eighth of the chunk, also if that is no whole
// number.
TEST(OneEighthRuleTest, IsExactForEverySize) {
  int close_calls = 0;
  for (size_t size = 100; size < 1000; ++size) {
    for (size_t repeated = size / 8; repeated < size / 8 + 12; ++repeated) {
      // Bytes without repetition, except at the end.
      std::string chunk;
      for (uint32_t i = 0; chunk.size() < size - repeated; ++i) {
        chunk.push_back(static_cast<char>((i * 2654435761u) >> 23));
      }
      chunk.append(repeated, 'x');
      std::string frame(MaxFrameSize(size), '\0');
      const size_t stored = EncodeFrame(chunk.data(), size, &frame[0]) -
                            kFrameHeaderSize - kChecksumSize;
      if (frame[0] == kCompressedFrame) {
        EXPECT_GE((size - stored) * 8, size) << size << " " << stored;
        if ((size - stored) * 8 < size + 8) ++close_calls;
      } else {
        EXPECT_EQ(stored, size);
      }
    }
  }
  EXPECT_GT(close_calls, 100) << "the data does not test the limit";
}

}  // namespace
}  // namespace psnappy
