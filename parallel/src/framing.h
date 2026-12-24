// Snappy framing format, one chunk at a time. See ../../framing_format.txt.
#ifndef PSNAPPY_FRAMING_H_
#define PSNAPPY_FRAMING_H_

#include <string>

namespace psnappy {

// The stream identifier frame that starts every .sz file.
const std::string& StreamHeader();

}  // namespace psnappy

#endif  // PSNAPPY_FRAMING_H_
