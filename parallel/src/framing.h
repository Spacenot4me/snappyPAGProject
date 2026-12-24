// Snappy framing format, one chunk at a time. See ../../framing_format.txt.
#ifndef PSNAPPY_FRAMING_H_
#define PSNAPPY_FRAMING_H_

#include <cstddef>
#include <cstdint>
#include <string>

namespace psnappy {

// The stream identifier frame that starts every .sz file.
const std::string& StreamHeader();

constexpr size_t kMaxChunkSize = 65536;  // Original bytes per frame.
constexpr size_t kFrameHeaderSize = 4;   // Type byte and 3-byte length.
constexpr size_t kChecksumSize = 4;

enum FrameType : uint8_t {
  kCompressedFrame = 0x00,
  kUncompressedFrame = 0x01,
};

// Space that EncodeFrame may use for a chunk of `chunk_size` bytes.
size_t MaxFrameSize(size_t chunk_size);

// Writes the complete frame of one chunk to `out` and returns its size. The
// chunk is stored uncompressed when Snappy saves less than one eighth of it.
size_t EncodeFrame(const char* chunk, size_t size, char* out);

// The original size that a data frame claims to have, or 0 if DecodeFrame would
// reject the frame because of its size.
size_t DecodedSize(uint8_t type, const char* body, size_t size);

// Restores one chunk from a data frame. `body` is everything after the frame
// header, and `out` has room for kMaxChunkSize bytes. Returns what is wrong
// with the frame, or an empty string.
std::string DecodeFrame(uint8_t type, const char* body, size_t size, char* out,
                        size_t* out_size);

}  // namespace psnappy

#endif  // PSNAPPY_FRAMING_H_
