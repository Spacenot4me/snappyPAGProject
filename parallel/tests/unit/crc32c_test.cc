#include "crc32c.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <string>

namespace psnappy {
namespace {

// The definition of CRC-32C, one bit at a time.
uint32_t SlowCrc32c(const char* data, size_t size) {
  uint32_t crc = 0xffffffffu;
  for (size_t i = 0; i < size; ++i) {
    crc ^= static_cast<unsigned char>(data[i]);
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78u : 0u);
    }
  }
  return ~crc;
}

uint32_t Crc(const std::string& s) { return Crc32c(s.data(), s.size()); }

// RFC 3720, section B.4.
TEST(Crc32cTest, MatchesThePublishedValues) {
  std::string ascending, descending;
  for (int i = 0; i < 32; ++i) {
    ascending.push_back(static_cast<char>(i));
    descending.push_back(static_cast<char>(31 - i));
  }
  EXPECT_EQ(Crc(std::string(32, '\0')), 0x8a9136aau);
  EXPECT_EQ(Crc(std::string(32, '\xff')), 0x62a8ab43u);
  EXPECT_EQ(Crc(ascending), 0x46dd794eu);
  EXPECT_EQ(Crc(descending), 0x113fdb5cu);
}

TEST(Crc32cTest, EmptyInputIsZero) { EXPECT_EQ(Crc(""), 0u); }

TEST(Crc32cTest, MatchesTheDefinitionAtEveryLengthAndAlignment) {
  std::mt19937 rng(1);
  std::string data(200, '\0');
  for (char& c : data) c = static_cast<char>(rng());
  for (size_t offset = 0; offset < 16; ++offset) {
    for (size_t size = 0; offset + size <= data.size(); ++size) {
      ASSERT_EQ(Crc32c(data.data() + offset, size),
                SlowCrc32c(data.data() + offset, size))
          << "offset " << offset << ", size " << size;
    }
  }
}

// framing_format.txt, section 3: rotate right by 15 bits, then add a constant.
TEST(Crc32cTest, MasksAsTheFormatRequires) {
  EXPECT_EQ(MaskCrc32c(0), 0xa282ead8u);
  EXPECT_EQ(MaskCrc32c(0x00008000u), 0xa282ead9u);
  EXPECT_EQ(MaskCrc32c(0x00000001u), 0xa284ead8u);
  EXPECT_EQ(MaskCrc32c(0xffffffffu), 0xa282ead7u);
}

}  // namespace
}  // namespace psnappy
