#include <gtest/gtest.h>

#include <random>
#include <string>
#include <vector>

#include "crc32c.h"
#include "framing.h"
#include "little_endian.h"
#include "snappy.h"

namespace psnappy {
namespace {

std::string Random(size_t size) {
  std::mt19937 rng(7);
  std::string s(size, '\0');
  for (char& c : s) c = static_cast<char>(rng());
  return s;
}

std::string Encode(const std::string& data) {
  std::vector<char> out(MaxFrameSize(data.size()));
  const size_t size = EncodeFrame(data.data(), data.size(), out.data());
  EXPECT_LE(size, out.size());
  return std::string(out.data(), size);
}

uint32_t Checksum(const std::string& data) {
  return MaskCrc32c(Crc32c(data.data(), data.size()));
}

TEST(EncodeFrameTest, CompressesRepetitiveData) {
  const std::string data(kMaxChunkSize, 'a');
  const std::string frame = Encode(data);
  EXPECT_EQ(frame[0], '\x00');
  EXPECT_EQ(LoadLittleEndian(&frame[1], 3), frame.size() - 4);
  EXPECT_EQ(LoadLittleEndian(&frame[4], 4), Checksum(data));
  EXPECT_LT(frame.size(), data.size() / 10);
  std::string plain;
  ASSERT_TRUE(snappy::Uncompress(&frame[8], frame.size() - 8, &plain));
  EXPECT_EQ(plain, data);
}

TEST(EncodeFrameTest, StoresRandomDataUncompressed) {
  const std::string data = Random(kMaxChunkSize);
  const std::string frame = Encode(data);
  EXPECT_EQ(frame[0], '\x01');
  EXPECT_EQ(LoadLittleEndian(&frame[1], 3), data.size() + 4);
  EXPECT_EQ(LoadLittleEndian(&frame[4], 4), Checksum(data));
  EXPECT_EQ(frame.substr(8), data);
}

TEST(EncodeFrameTest, HandlesOneByte) {
  const std::string frame = Encode("x");
  EXPECT_EQ(frame[0], '\x01');
  EXPECT_EQ(LoadLittleEndian(&frame[1], 3), 5u);
  EXPECT_EQ(frame.substr(8), "x");
}

// specs.md 5.2: uncompressed when Snappy saves less than one eighth.
TEST(EncodeFrameTest, NeedsToSaveOneEighth) {
  const std::string noise = Random(kMaxChunkSize);
  for (size_t repeated = 0; repeated <= 16384; repeated += 512) {
    const std::string data =
        noise.substr(0, kMaxChunkSize - repeated) + std::string(repeated, 'z');
    std::string compressed;
    snappy::Compress(data.data(), data.size(), &compressed);
    const bool worth_it = compressed.size() <= data.size() - data.size() / 8;
    const std::string frame = Encode(data);
    EXPECT_EQ(frame[0] == '\x00', worth_it) << repeated;
  }
}

}  // namespace
}  // namespace psnappy
