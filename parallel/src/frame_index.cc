#include "frame_index.h"

#include "framing.h"
#include "little_endian.h"

namespace psnappy {
namespace {

constexpr uint8_t kFirstSkippable = 0x80;
constexpr uint8_t kStreamIdentifier = 0xff;

std::string At(const std::string& problem, uint64_t position) {
  return problem + " at byte " + std::to_string(position);
}

}  // namespace

std::string IndexFrames(uint64_t file_size, const ReadAt& read,
                        std::vector<Frame>* frames) {
  const std::string& identifier = StreamHeader();
  if (file_size < identifier.size()) return "not a Snappy framed (.sz) file";

  // Larger frames cannot come from a chunk of at most 64 KiB, and accepting
  // them would let a damaged file decide how much memory is used.
  const size_t largest = MaxFrameSize(kMaxChunkSize) - kFrameHeaderSize;
  uint64_t position = 0;
  while (position < file_size) {
    const uint64_t left = file_size - position;
    char header[kFrameHeaderSize];
    if (left < sizeof(header)) return At("incomplete frame", position);
    if (!read(position, sizeof(header), header)) {
      return At("cannot read", position);
    }
    const uint8_t type = static_cast<uint8_t>(header[0]);
    const uint32_t size = LoadLittleEndian(header + 1, 3);
    const uint64_t body = position + sizeof(header);

    if (type == kStreamIdentifier || position == 0) {
      std::string found(identifier.size(), '\0');
      const bool right_size = sizeof(header) + size == found.size();
      if (right_size && left < found.size()) {
        return At("incomplete frame", position);
      }
      if (right_size && !read(position, found.size(), &found[0])) {
        return At("cannot read", position);
      }
      if (found != identifier) {
        return position == 0 ? "not a Snappy framed (.sz) file"
                             : At("invalid stream identifier", position);
      }
    } else if (left - sizeof(header) < size) {
      return At("incomplete frame", position);
    } else if (type == kCompressedFrame || type == kUncompressedFrame) {
      if (size > largest) return At("frame is too large", position);
      frames->push_back({body, size, type});
    } else if (type < kFirstSkippable) {
      return At("unsupported frame type", position);
    }
    position = body + size;
  }
  return "";
}

}  // namespace psnappy
