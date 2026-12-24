#include "crc32c.h"

#include <array>

#include "little_endian.h"

namespace psnappy {
namespace {

using Tables = std::array<std::array<uint32_t, 256>, 8>;

// Slice-by-8: eight bytes per step, so that the checksum does not cost more time
// than Snappy itself.
Tables MakeTables() {
  Tables t{};
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t crc = i;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78u : 0u);
    }
    t[0][i] = crc;
  }
  for (uint32_t i = 0; i < 256; ++i) {
    for (size_t k = 1; k < 8; ++k) {
      t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 0xff];
    }
  }
  return t;
}

}  // namespace

uint32_t Crc32c(const char* data, size_t size) {
  static const Tables t = MakeTables();
  uint32_t crc = 0xffffffffu;
  for (; size >= 8; size -= 8, data += 8) {
    const uint32_t lo = LoadLittleEndian(data, 4) ^ crc;
    const uint32_t hi = LoadLittleEndian(data + 4, 4);
    crc = t[7][lo & 0xff] ^ t[6][(lo >> 8) & 0xff] ^ t[5][(lo >> 16) & 0xff] ^
          t[4][lo >> 24] ^ t[3][hi & 0xff] ^ t[2][(hi >> 8) & 0xff] ^
          t[1][(hi >> 16) & 0xff] ^ t[0][hi >> 24];
  }
  for (; size > 0; --size, ++data) {
    crc = (crc >> 8) ^ t[0][(crc ^ static_cast<unsigned char>(*data)) & 0xff];
  }
  return ~crc;
}

uint32_t MaskCrc32c(uint32_t crc) {
  return ((crc >> 15) | (crc << 17)) + 0xa282ead8u;
}

}  // namespace psnappy
