// Snappy framing format (see ../framing_format.txt): one 64 KiB chunk at a time.
#ifndef PARALLEL_FRAMING_H_
#define PARALLEL_FRAMING_H_

#include <cstddef>
#include <cstdint>
#include <vector>

namespace framing {

constexpr size_t kChunkSize = 65536;      // Maximum uncompressed bytes per chunk.
constexpr size_t kFrameHeaderSize = 4;    // Type byte + 3-byte length.
constexpr size_t kChecksumSize = 4;
constexpr size_t kStreamHeaderSize = 10;
extern const char kStreamHeader[kStreamHeaderSize];

enum FrameType : uint8_t {
  kCompressed = 0x00,
  kUncompressed = 0x01,
  kFirstSkippable = 0x80,  // 0x80-0xfe carry no file data; 0x02-0x7f are errors.
  kStreamIdentifier = 0xff,
};

// Masked CRC-32C, as stored in every data frame.
uint32_t MaskedCrc32c(const char* data, size_t size);

// Compresses one chunk of at most kChunkSize bytes and appends its complete
// frame to `out`. Stores the chunk raw if Snappy saves less than 1/8.
void AppendFrame(const char* data, size_t size, std::vector<char>* out);

// Decodes the body (checksum + data) of one data frame and appends the original
// bytes to `out`. Returns nullptr on success, or what is wrong with the frame.
const char* AppendDecoded(uint8_t type, const char* body, size_t size,
                          std::vector<char>* out);

}  // namespace framing

#endif  // PARALLEL_FRAMING_H_
