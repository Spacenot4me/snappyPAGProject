// Command line of the MPI program. See specs.md, section 6.1.
#ifndef PSNAPPY_OPTIONS_H_
#define PSNAPPY_OPTIONS_H_

#include <cstdint>
#include <string>
#include <vector>

namespace psnappy {

struct Options {
  bool compress = true;
  std::string input;
  std::string output;
  uint32_t chunk_size = 65536;  // Bytes.
  uint32_t batch = 16;          // Chunks per message.
  bool force = false;
  bool in_memory = false;
};

extern const char kUsage[];

// Returns what is wrong with the arguments, or an empty string.
std::string ParseOptions(const std::vector<std::string>& args,
                         Options* options);

}  // namespace psnappy

#endif  // PSNAPPY_OPTIONS_H_
