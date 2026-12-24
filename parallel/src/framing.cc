#include "framing.h"

#include <cstring>

#include "crc32c.h"
#include "little_endian.h"
#include "snappy.h"

namespace psnappy {

const std::string& StreamHeader() {
  static const std::string header("\xff\x06\x00\x00sNaPpY", 10);
  return header;
}

size_t MaxFrameSize(size_t chunk_size) {
  return kFrameHeaderSize + kChecksumSize +
         snappy::MaxCompressedLength(chunk_size);
}

size_t EncodeFrame(const char* chunk, size_t size, char* out) {
  char* const data = out + kFrameHeaderSize + kChecksumSize;
  size_t stored = 0;
  snappy::RawCompress(chunk, size, data, &stored);
  FrameType type = kCompressedFrame;
  if (stored > size - size / 8) {
    type = kUncompressedFrame;
    stored = size;
    std::memcpy(data, chunk, size);
  }
  out[0] = static_cast<char>(type);
  StoreLittleEndian(static_cast<uint32_t>(kChecksumSize + stored), 3, out + 1);
  StoreLittleEndian(MaskCrc32c(Crc32c(chunk, size)), 4, out + kFrameHeaderSize);
  return kFrameHeaderSize + kChecksumSize + stored;
}

size_t DecodedSize(uint8_t type, const char* body, size_t size) {
  if (size < kChecksumSize) return 0;
  size_t length = size - kChecksumSize;
  if (type == kCompressedFrame &&
      !snappy::GetUncompressedLength(body + kChecksumSize, length, &length)) {
    return 0;
  }
  return length > kMaxChunkSize ? 0 : length;
}

std::string DecodeFrame(uint8_t type, const char* body, size_t size, char* out,
                        size_t* out_size) {
  if (size < kChecksumSize) return "frame is too short";
  const char* const data = body + kChecksumSize;
  const size_t stored = size - kChecksumSize;

  size_t length = stored;
  if (type == kCompressedFrame &&
      !snappy::GetUncompressedLength(data, stored, &length)) {
    return "invalid Snappy data";
  }
  if (length > kMaxChunkSize) return "frame holds more than 64 KiB";
  if (type == kUncompressedFrame) {
    std::memcpy(out, data, length);
  } else if (!snappy::RawUncompress(data, stored, out)) {
    return "invalid Snappy data";
  }
  if (MaskCrc32c(Crc32c(out, length)) != LoadLittleEndian(body, 4)) {
    return "wrong checksum";
  }
  *out_size = length;
  return "";
}

}  // namespace psnappy
