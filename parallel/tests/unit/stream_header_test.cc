#include <gtest/gtest.h>

#include <string>

#include "framing.h"

namespace psnappy {
namespace {

// framing_format.txt, section 4.1.
TEST(StreamHeaderTest, HasTheTenBytesFromTheFormatDescription) {
  EXPECT_EQ(StreamHeader(), std::string("\xff\x06\x00\x00sNaPpY", 10));
}

}  // namespace
}  // namespace psnappy
