// Finds the data frames of a .sz file without reading their contents.
#ifndef PSNAPPY_FRAME_INDEX_H_
#define PSNAPPY_FRAME_INDEX_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace psnappy {

// Where the body of one data frame is, after its 4-byte header.
struct Frame {
  uint64_t offset;
  uint32_t size;
  uint32_t type;
};

// Reads exactly `size` bytes at `offset`, or returns false.
using ReadAt = std::function<bool(uint64_t offset, size_t size, char* out)>;

// Follows the frame headers from start to end. Returns what is wrong with the
// file, or an empty string.
std::string IndexFrames(uint64_t file_size, const ReadAt& read,
                        std::vector<Frame>* frames);

}  // namespace psnappy

#endif  // PSNAPPY_FRAME_INDEX_H_
