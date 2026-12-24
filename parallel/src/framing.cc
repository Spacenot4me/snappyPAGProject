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

}  // namespace psnappy
