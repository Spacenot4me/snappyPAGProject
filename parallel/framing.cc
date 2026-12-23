#include "framing.h"

#include <array>
#include <cstring>

#include "snappy.h"

namespace framing {

const char kStreamHeader[kStreamHeaderSize] = {
    '\xff', '\x06', '\x00', '\x00', 's', 'N', 'a', 'P', 'p', 'Y'};

namespace {

using CrcTables = std::array<std::array<uint32_t, 256>, 8>;

// Tables for the slice-by-8 method: eight bytes per step instead of one, so
// that the checksum does not cost more than Snappy itself.
CrcTables MakeCrcTables() {
  CrcTables t{};
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t crc = i;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78u : 0u);
    }
    t[0][i] = crc;
  }
  for (uint32_t i = 0; i < 256; ++i) {
    for (int k = 1; k < 8; ++k) {
      t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 0xff];
    }
  }
  return t;
}

uint32_t LoadLe32(const unsigned char* p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
         static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
}

void StoreLe(uint32_t value, int bytes, char* p) {
  for (int i = 0; i < bytes; ++i) p[i] = static_cast<char>(value >> (8 * i));
}

}  // namespace

uint32_t MaskedCrc32c(const char* data, size_t size) {
  static const CrcTables t = MakeCrcTables();
  const unsigned char* p = reinterpret_cast<const unsigned char*>(data);
  uint32_t crc = 0xffffffffu;
  for (; size >= 8; size -= 8, p += 8) {
    const uint32_t lo = LoadLe32(p) ^ crc;
    const uint32_t hi = LoadLe32(p + 4);
    crc = t[7][lo & 0xff] ^ t[6][(lo >> 8) & 0xff] ^ t[5][(lo >> 16) & 0xff] ^
          t[4][lo >> 24] ^ t[3][hi & 0xff] ^ t[2][(hi >> 8) & 0xff] ^
          t[1][(hi >> 16) & 0xff] ^ t[0][hi >> 24];
  }
  for (; size > 0; --size, ++p) crc = (crc >> 8) ^ t[0][(crc ^ *p) & 0xff];
  crc = ~crc;
  return ((crc >> 15) | (crc << 17)) + 0xa282ead8u;
}

void AppendFrame(const char* data, size_t size, std::vector<char>* out) {
  const size_t start = out->size();
  const size_t body = start + kFrameHeaderSize + kChecksumSize;
  out->resize(body + snappy::MaxCompressedLength(size));

  size_t stored = 0;
  snappy::RawCompress(data, size, out->data() + body, &stored);
  FrameType type = kCompressed;
  if (stored >= size - size / 8) {
    type = kUncompressed;
    stored = size;
    std::memcpy(out->data() + body, data, size);
  }

  char* header = out->data() + start;
  header[0] = static_cast<char>(type);
  StoreLe(static_cast<uint32_t>(kChecksumSize + stored), 3, header + 1);
  StoreLe(MaskedCrc32c(data, size), 4, header + kFrameHeaderSize);
  out->resize(body + stored);
}

const char* AppendDecoded(uint8_t type, const char* body, size_t size,
                          std::vector<char>* out) {
  if (size < kChecksumSize) return "frame is too short for its checksum";
  const uint32_t expected =
      LoadLe32(reinterpret_cast<const unsigned char*>(body));
  const char* data = body + kChecksumSize;
  size -= kChecksumSize;

  size_t length = size;
  if (type == kCompressed &&
      !snappy::GetUncompressedLength(data, size, &length)) {
    return "bad Snappy length";
  }
  if (length > kChunkSize) return "chunk is larger than 64 KiB";

  const size_t start = out->size();
  out->resize(start + length);
  if (type == kCompressed) {
    if (!snappy::RawUncompress(data, size, out->data() + start)) {
      return "bad Snappy data";
    }
  } else if (length > 0) {
    std::memcpy(out->data() + start, data, length);
  }
  if (MaskedCrc32c(out->data() + start, length) != expected) {
    return "checksum mismatch";
  }
  return nullptr;
}

}  // namespace framing
