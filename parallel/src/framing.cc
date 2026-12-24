#include "framing.h"

namespace psnappy {

const std::string& StreamHeader() {
  static const std::string header("\xff\x06\x00\x00sNaPpY", 10);
  return header;
}

}  // namespace psnappy
