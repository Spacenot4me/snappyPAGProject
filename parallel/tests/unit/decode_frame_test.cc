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

struct Decoded {
  std::string error;
  std::string data;
};

// `body` is what follows the 4-byte frame header.
Decoded Decode(uint8_t type, const std::string& body) {
  std::vector<char> out(kMaxChunkSize);
  size_t size = 0;
  Decoded result;
  result.error = DecodeFrame(type, body.data(), body.size(), out.data(), &size);
  if (result.error.empty()) result.data.assign(out.data(), size);
  return result;
}

std::string Body(const std::string& original, const std::string& stored) {
  std::string body(4, '\0');
  StoreLittleEndian(MaskCrc32c(Crc32c(original.data(), original.size())), 4,
                    &body[0]);
  return body + stored;
}

std::string Compressed(const std::string& data) {
  std::string out;
  snappy::Compress(data.data(), data.size(), &out);
  return out;
}

TEST(DecodeFrameTest, ReversesEncodeFrame) {
  std::mt19937 rng(3);
  for (size_t size : {size_t{1}, size_t{100}, size_t{65535}, kMaxChunkSize}) {
    for (bool random : {false, true}) {
      std::string data(size, 'q');
      if (random) {
        for (char& c : data) c = static_cast<char>(rng());
      }
      std::vector<char> frame(MaxFrameSize(size));
      frame.resize(EncodeFrame(data.data(), size, frame.data()));
      const Decoded decoded = Decode(static_cast<uint8_t>(frame[0]),
                                     std::string(frame.begin() + 4, frame.end()));
      EXPECT_EQ(decoded.error, "");
      EXPECT_EQ(decoded.data, data);
    }
  }
}

TEST(DecodeFrameTest, AcceptsFramesWithoutData) {
  EXPECT_EQ(Decode(kUncompressedFrame, Body("", "")).error, "");
  EXPECT_EQ(Decode(kCompressedFrame, Body("", Compressed(""))).error, "");
}

TEST(DecodeFrameTest, RejectsAWrongChecksum) {
  std::string plain = Body("hello", "hello");
  plain[0] ^= 1;
  EXPECT_EQ(Decode(kUncompressedFrame, plain).error, "wrong checksum");
  std::string packed = Body("hello", Compressed("jello"));
  EXPECT_EQ(Decode(kCompressedFrame, packed).error, "wrong checksum");
}

TEST(DecodeFrameTest, RejectsABodyWithoutChecksum) {
  EXPECT_EQ(Decode(kCompressedFrame, "abc").error, "frame is too short");
  EXPECT_EQ(Decode(kUncompressedFrame, "").error, "frame is too short");
}

TEST(DecodeFrameTest, RejectsInvalidSnappyData) {
  const std::string data(1000, 'a');
  const std::string packed = Compressed(data);
  EXPECT_EQ(Decode(kCompressedFrame, Body(data, "")).error,
            "invalid Snappy data");
  EXPECT_EQ(Decode(kCompressedFrame,
                   Body(data, packed.substr(0, packed.size() - 1)))
                .error,
            "invalid Snappy data");
}

TEST(DecodeFrameTest, RejectsMoreThan64KiB) {
  const std::string data(kMaxChunkSize + 1, 'a');
  EXPECT_EQ(Decode(kCompressedFrame, Body(data, Compressed(data))).error,
            "frame holds more than 64 KiB");
  EXPECT_EQ(Decode(kUncompressedFrame, Body(data, data)).error,
            "frame holds more than 64 KiB");
}

}  // namespace
}  // namespace psnappy
