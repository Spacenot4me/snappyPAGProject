#include "options.h"

namespace psnappy {
namespace {

// Accepts plain digits only, so that "+1", " 1" and "16k" are errors.
bool ParseNumber(const std::string& text, uint32_t max, uint32_t* value) {
  if (text.empty() || text.size() > 9) return false;
  uint32_t number = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
    number = number * 10 + static_cast<uint32_t>(c - '0');
  }
  if (number < 1 || number > max) return false;
  *value = number;
  return true;
}

}  // namespace

const char kUsage[] =
    "usage: psnappy compress   INPUT OUTPUT [--chunk-size KIB] [options]\n"
    "       psnappy decompress INPUT OUTPUT [options]\n"
    "options:\n"
    "  --chunk-size KIB  original data per chunk, 1 to 64 (default 64)\n"
    "  --batch CHUNKS    chunks per message, 1 to 4096 (default 16)\n"
    "  --force           replace an existing output file\n"
    "  --in-memory       leave file reading and writing out of the timing\n";

std::string ParseOptions(const std::vector<std::string>& args,
                         Options* options) {
  std::vector<std::string> names;
  bool only_names = false;
  bool has_chunk_size = false;
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string& arg = args[i];
    const std::string next = i + 1 < args.size() ? args[i + 1] : "";
    if (only_names || arg.empty() || arg[0] != '-') {
      names.push_back(arg);
    } else if (arg == "--") {
      only_names = true;
    } else if (arg == "--force") {
      options->force = true;
    } else if (arg == "--in-memory") {
      options->in_memory = true;
    } else if (arg == "--chunk-size") {
      uint32_t kib = 0;
      if (!ParseNumber(next, 64, &kib)) {
        return "--chunk-size must be a whole number from 1 to 64";
      }
      options->chunk_size = kib * 1024;
      has_chunk_size = true;
      ++i;
    } else if (arg == "--batch") {
      if (!ParseNumber(next, 4096, &options->batch)) {
        return "--batch must be a whole number from 1 to 4096";
      }
      ++i;
    } else {
      return "unknown option '" + arg + "'";
    }
  }

  if (!names.empty() && names[0] != "compress" && names[0] != "decompress") {
    return "unknown operation '" + names[0] + "', use compress or decompress";
  }
  if (names.size() != 3) {
    return "expected an operation, an input file and an output file";
  }
  options->compress = names[0] == "compress";
  options->input = names[1];
  options->output = names[2];
  if (has_chunk_size && !options->compress) {
    return "--chunk-size only applies to compress";
  }
  return "";
}

}  // namespace psnappy
